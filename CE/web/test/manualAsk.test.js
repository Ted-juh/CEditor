// manualAsk.js asks Claude, with the user's own key, to read a passage the format reader has no words
// for, and turns its answer into a choice from the same short list. These tests stand a client in for
// the SDK: what is sent is checked byte for byte against what the screen shows, and an answer that
// quotes something not sent, or picks something not listed, is refused. The manual is made up.

import test from 'node:test';
import assert from 'node:assert/strict';
import { readManualText } from '../src/CE_Application/utils/manualImport.js';
import { readMessageFormat } from '../src/CE_Application/utils/manualFormat.js';
import { checksumDecision, dumpDecision } from '../src/CE_Application/utils/formatDecisions.js';
import { askRequest, askClaude, judgeAnswer, passagesFor, ASK_MODEL } from '../src/CE_Application/utils/manualAsk.js';

const MANUAL = [
  'SYSTEM EXCLUSIVE',
  'Parameter Change',
  'F0H 2FH 0nH 21H 12H aaH bbH ccH ddH ... eeH sum F7H',
  'aa bb cc : parameter address',
  'dd ... ee : value',
  '',
  'Error checking',
  'The byte before F7H is formed by adding the address and value bytes together,',
  'negating the total, and keeping only its lowest seven bits.',
  '',
  'Connections',
  'Use a standard MIDI cable.',
  'Keep the cable short.',
  'Unrelated text about the warranty, which is not sent.',
].join('\n');

const pagesOf = (text) => readManualText(text).pages;

/** A client standing in for the SDK: it records what it was sent and answers what it is given. */
function stub(reply) {
  const sent = [];
  return {
    sent,
    beta: { messages: { create: async (body) => { sent.push(body); return typeof reply === 'function' ? reply(body) : reply; } } },
  };
}
const answering = (answer, extra = {}) => ({ model: ASK_MODEL, stop_reason: 'end_turn', content: [{ type: 'text', text: JSON.stringify(answer) }], ...extra });

test('the passages sent are the lines about the part, with the diagram, and not the rest of the manual', () => {
  const pages = pagesOf(MANUAL);
  const format = readMessageFormat(pages);
  const passages = passagesFor(pages, 'checksum', { format });
  const text = passages.map((p) => p.text).join('\n');
  assert.match(text, /p\.1 l\.3: F0H 2FH 0nH 21H 12H/);
  assert.match(text, /negating the total, and keeping only its lowest seven bits\./);
  assert.doesNotMatch(text, /warranty/);
});

test('the request: the list, the passages, and an answer held to the list by its schema', () => {
  const pages = pagesOf(MANUAL);
  const format = readMessageFormat(pages);
  const decision = checksumDecision(format);
  const request = askRequest('checksum', { pages, format, options: decision.options });
  assert.equal(request.model, ASK_MODEL);
  assert.match(request.prompt, /^Which checksum/);
  for (const o of decision.options) assert.ok(request.prompt.includes(`- ${o.key}: ${o.label}`), o.key);
  assert.deepEqual(request.schema.properties.choice.enum, [...decision.options.map((o) => o.key), 'none-fits']);
  assert.equal(request.schema.additionalProperties, false);
  // Nothing to send where the manual says nothing about it, or there is nothing to choose.
  assert.equal(askRequest('checksum', { pages: pagesOf('Just a chart\n74 Cutoff 0-127'), options: decision.options }), null);
  assert.equal(askRequest('checksum', { pages, format, options: decision.options.slice(0, 1) }), null);
});

test('sent as shown, the answer taken as a choice, and the same judges then say what it is worth', async () => {
  const pages = pagesOf(MANUAL);
  const format = readMessageFormat(pages);
  const request = askRequest('checksum', { pages, format, options: checksumDecision(format).options });
  const client = stub(answering({ choice: 'roland-7bit|address', quote: 'negating the total, and keeping only its lowest seven bits.', page: 1, line: 9, reason: 'Negated sum, low 7 bits, from the address.' }));
  const out = await askClaude(request, { client });
  const [body] = client.sent;
  assert.equal(body.model, ASK_MODEL);
  assert.equal(body.system, request.system);
  assert.deepEqual(body.messages, [{ role: 'user', content: request.prompt }]);
  assert.deepEqual(body.output_config, { format: { type: 'json_schema', schema: request.schema } });
  assert.deepEqual(body.betas, ['server-side-fallback-2026-07-01']);
  assert.equal(body.fallbacks, 'default');
  assert.ok(out.ok, out.error);
  assert.equal(out.choice, 'roland-7bit|address');
  assert.match(out.label, /^Roland/);
  // The choice goes where a click on the list would, and is judged the same way.
  const chosen = checksumDecision(format, { choice: out.choice });
  assert.equal(chosen.chosen.key, 'roland-7bit|address');
});

test('an answer is refused when it picks off the list, quotes what was not sent, or points at a line not sent', () => {
  const pages = pagesOf(MANUAL);
  const format = readMessageFormat(pages);
  const request = askRequest('checksum', { pages, format, options: checksumDecision(format).options });
  const quote = 'negating the total, and keeping only its lowest seven bits.';
  assert.ok(judgeAnswer(request, { choice: 'none-fits', quote, page: 1, line: 9, reason: '' }).ok);
  assert.match(judgeAnswer(request, { choice: 'crc-16|data', quote, page: 1, line: 9 }).problems.join(' '), /not on the list/);
  assert.match(judgeAnswer(request, { choice: 'none', quote: 'The checksum is a CRC.', page: 1, line: 9 }).problems.join(' '), /not in what was sent/);
  assert.match(judgeAnswer(request, { choice: 'none', quote, page: 1, line: 40 }).problems.join(' '), /line 40 was not sent/);
});

test('what goes wrong comes back in words, and nothing is chosen', async () => {
  const pages = pagesOf(MANUAL);
  const format = readMessageFormat(pages);
  const request = askRequest('checksum', { pages, format, options: checksumDecision(format).options });
  assert.match((await askClaude(request, { client: stub({ stop_reason: 'refusal', content: [] }) })).error, /declined/);
  assert.match((await askClaude(request, { client: stub({ stop_reason: 'end_turn', content: [{ type: 'text', text: 'Roland, I think' }] }) })).error, /not in the form/);
  const thrown = { beta: { messages: { create: async () => { throw new Error('offline'); } } } };
  assert.match((await askClaude(request, { client: thrown })).error, /offline/);
  const offList = await askClaude(request, { client: stub(answering({ choice: 'crc|data', quote: 'x', page: 1, line: 1, reason: '' })) });
  assert.equal(offList.ok, false);
  // No key and no client: nothing is sent.
  assert.match((await askClaude(request, {})).error, /API key is needed/);
});

test('packing: the words about it sent, and the list is the packing decision\'s', () => {
  const text = [
    'Program Data Dump',
    'F0H 01H 2AH 02H <data> F7H',
    'Each group of seven data bytes is preceded by a byte holding their high bits, the first byte\'s in bit 0.',
  ].join('\n');
  const pages = pagesOf(text);
  const format = readMessageFormat(pages);
  const options = dumpDecision(format).options;
  const request = askRequest('packing', { pages, format, options: options.length > 1 ? options : [{ key: 'none', label: 'Not packed' }, { key: 'msb-low-first', label: 'Packed' }] });
  assert.match(request.prompt, /preceded by a byte holding their high bits/);
  assert.match(request.prompt, /- msb-low-first: /);
});
