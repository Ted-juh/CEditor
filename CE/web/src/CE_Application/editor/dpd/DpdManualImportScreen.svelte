<script>
  // From the manual — S1 and S2 of reading a profile out of its maker's manual (utils/manualImport.js,
  // utils/manualScan.js; docs/design/tier-3-moonshots.md §1). Assisted transcription, not extraction:
  // the page on the left, what was read from it on the right, each row lit on the page where it was
  // found, so a misread is fixed by a glance at the page rather than found later on the synth.
  //
  // A page that is a picture (a scanned PDF's, or a photograph opened as an image) is read when asked:
  // it takes a few seconds a page, and of a manual's two hundred pictures only the chart's are wanted.
  // Once read, the page is shown as the reader saw it, straightened, so its rows' boxes sit on it.
  //
  // Nothing here is verified. Every parameter it makes is marked imported, cites its page and line,
  // and stays unverified until the hardware confirms it. So does the message format, when the manual
  // gives one (utils/manualFormat.js): the IDs, and each message's bytes as a profile's message shape.
  import { untrack } from 'svelte';
  import {
    addCandidatesToModel, candidatesToModel, changeShape, closeManual, findCandidates, readManualPdf, readManualText,
    readOptions, readRange, sha256Hex,
  } from '../../utils/manualImport.js';
  import {
    SCAN_EXTENSIONS, grayFromRgba, readScannedPage, renderPdfPageGray, scanNotes, shrinkGray,
  } from '../../utils/manualScan.js';
  import { repairNames } from '../../utils/nameRepair.js';
  import { formatPlan, formatToModel, readMessageFormat, shapeChecksum } from '../../utils/manualFormat.js';
  import { checksumDecision, chosenChecksum, chosenPacking, dumpDecision, longDecision, shownDecision } from '../../utils/formatDecisions.js';
  import { askClaude, askRequest, storedKey, storeKey } from '../../utils/manualAsk.js';

  let { model = null, merged = null, shown = true, onAdopt, onVerify } = $props();

  let manual = $state.raw(null);
  let fileName = $state('');
  let sha256 = $state('');
  let reading = $state(null);
  let error = $state('');
  let rows = $state([]);
  let pageNumber = $state(1);
  let selectedKey = $state(null);
  let scope = $state('page');
  let show = $state('all');
  let search = $state('');
  let label = $state('');
  let result = $state(null);
  let dragging = $state(false);
  // Reading pictures: `{ page, done, of, status }` while it runs.
  let ocr = $state(null);
  // The pages to read from their pictures, as typed: null until typed, when they follow the page shown
  // (from) and the last page (to). A scanned manual's chart is a few pages near the back (a D-50's
  // owner's manual: pages 108 to 124 of 124), and one page at a time or all of them were the choices.
  let rangeFrom = $state(null);
  let rangeTo = $state(null);
  // The message format, when the manual gives one: what was read, and which of it to add.
  let format = $state.raw(null);
  let view = $state('rows');
  let chosenShapes = $state({});
  let takeIds = $state(true);
  let selectedShape = $state(null);

  const LIST_LIMIT = 400;
  /** How wide a page read from a picture is kept for showing. */
  const SHOWN_WIDTH = 1400;
  const isImageFile = (file) => SCAN_EXTENSIONS.some((ext) => file.name.toLowerCase().endsWith(ext)) || /^image\//.test(file.type);

  // Not state: the pictures of an image manual's pages until each is read, the recogniser once
  // started, the stop for a reading under way, and the shown pages' object URLs.
  let pictures = new Map();
  let recogniser = null;
  let stopReading = null;
  let pictureUrls = [];
  // Counts the files opened, so a reading under way knows when its manual has been put away.
  let opened = 0;

  // --- Opening a manual ---------------------------------------------------------------------------

  async function openFiles(list) {
    const files = [...(list ?? [])];
    if (!files.length) return;
    // Photographs of a chart's pages, opened together, are one manual of that many pages.
    if (files.length > 1 && files.every(isImageFile)) return openFile(files.sort((p, q) => p.name.localeCompare(q.name, undefined, { numeric: true })));
    return openFile(files[0]);
  }

  async function openFile(fileOrFiles) {
    const files = Array.isArray(fileOrFiles) ? fileOrFiles : [fileOrFiles];
    const file = files[0];
    if (!file) return;
    error = '';
    result = null;
    reading = { page: 0, of: 0 };
    stopReading?.();
    opened += 1;
    try {
      const bytes = new Uint8Array(await file.arrayBuffer());
      const isPdf = /\.pdf$/i.test(file.name) || String.fromCharCode(...bytes.subarray(0, 5)) === '%PDF-';
      let images = null;
      let next;
      if (isPdf) next = await readManualPdf(bytes, { onProgress: (page, of) => { reading = { page, of }; } });
      else if (isImageFile(file)) {
        images = [];
        for (const [i, f] of files.entries()) {
          reading = { page: i + 1, of: files.length };
          images.push(await decodePicture(f));
        }
        next = pictureManual(images);
        // Each picture shown as it is until it is read, smaller.
        for (const [i, gray] of images.entries()) next.pages[i].preview = await pictureUrl(shrinkGray(gray, SHOWN_WIDTH));
      } else next = readManualText(new TextDecoder().decode(bytes));
      if (!next.ok) {
        error = next.error || 'This file could not be read.';
        return;
      }
      closeManual(manual);
      forgetPictures(next.pages.map((p) => p.preview).filter(Boolean));
      pictures = new Map((images ?? []).map((gray, i) => [i + 1, gray]));
      manual = next;
      fileName = files.length > 1 ? `${file.name} and ${files.length - 1} more` : file.name;
      sha256 = files.length > 1 ? '' : await sha256Hex(bytes);
      rows = findCandidates(next.pages).rows;
      readFormat(next.pages);
      view = rows.length || !format?.shapes.length ? 'rows' : 'format';
      label = next.title || file.name.replace(/\.[^.]+$/, '');
      const first = rows[0];
      selectedKey = first?.key ?? null;
      pageNumber = first?.page ?? 1;
      rangeFrom = null;
      rangeTo = null;
      scope = 'page';
      show = 'all';
      search = '';
    } catch (e) {
      error = `This file could not be read: ${e?.message ?? e}`;
    } finally {
      reading = null;
    }
  }

  function pick(event) {
    openFiles(event.currentTarget.files);
    event.currentTarget.value = '';
  }

  function drop(event) {
    event.preventDefault();
    dragging = false;
    openFiles(event.dataTransfer?.files);
  }

  $effect(() => () => {
    closeManual(untrack(() => manual));
    stopReading?.();
    forgetPictures();
    recogniser?.stop();
    recogniser = null;
  });

  // --- Pictures -----------------------------------------------------------------------------------

  /** An image file as a grey picture, turned the way the camera says it was held. */
  async function decodePicture(file) {
    const bitmap = await createImageBitmap(file);
    try {
      const canvas = blankCanvas(bitmap.width, bitmap.height);
      const ctx = canvas.getContext('2d', { willReadFrequently: true });
      ctx.fillStyle = '#fff';
      ctx.fillRect(0, 0, canvas.width, canvas.height);
      ctx.drawImage(bitmap, 0, 0);
      return grayFromRgba(ctx.getImageData(0, 0, canvas.width, canvas.height).data, canvas.width, canvas.height);
    } catch (e) {
      throw new Error(`${file.name} is not a picture this can open (${e?.message ?? e})`);
    } finally {
      bitmap.close?.();
    }
  }

  function blankCanvas(width, height) {
    const canvas = document.createElement('canvas');
    canvas.width = width;
    canvas.height = height;
    return canvas;
  }

  /** Image files as a manual whose every page is a picture, not yet read. */
  function pictureManual(images) {
    const pages = images.map((gray, i) => ({ number: i + 1, width: gray.width, height: gray.height, imageOnly: true, lines: [] }));
    return { ok: true, kind: 'image', doc: null, pages, pageCount: pages.length, imageOnlyPages: pages.map((p) => p.number), title: '' };
  }

  /** A grey picture as an object URL of a PNG, for showing. */
  async function pictureUrl(gray) {
    const canvas = blankCanvas(gray.width, gray.height);
    const ctx = canvas.getContext('2d');
    const rgba = ctx.createImageData(gray.width, gray.height);
    for (let i = 0, j = 0; i < gray.data.length; i += 1, j += 4) {
      rgba.data[j] = rgba.data[j + 1] = rgba.data[j + 2] = gray.data[i];
      rgba.data[j + 3] = 255;
    }
    ctx.putImageData(rgba, 0, 0);
    const blob = await new Promise((resolve) => { canvas.toBlob(resolve, 'image/png'); });
    const url = URL.createObjectURL(blob);
    pictureUrls.push(url);
    return url;
  }

  /** Lets go of the shown pictures, but for `keep`, and of the pictures not yet read. */
  function forgetPictures(keep = []) {
    for (const url of pictureUrls) if (!keep.includes(url)) URL.revokeObjectURL(url);
    pictureUrls = pictureUrls.filter((url) => keep.includes(url));
    pictures = new Map();
  }

  let unreadPictures = $derived((manual?.pages ?? []).filter((p) => p.imageOnly && !p.scanned).map((p) => p.number));
  /** A typed page number, whole and inside the manual; null for one left empty. */
  const pageIn = (value) => {
    const n = Math.round(Number(value));
    return value === '' || value == null || !Number.isFinite(n) ? null : Math.min(Math.max(n, 1), pageCount || 1);
  };
  let rangeStart = $derived(Math.min(rangeFrom ?? pageNumber, rangeTo ?? pageCount));
  let rangeEnd = $derived(Math.max(rangeFrom ?? pageNumber, rangeTo ?? pageCount));
  let unreadInRange = $derived(unreadPictures.filter((n) => n >= rangeStart && n <= rangeEnd));
  let vocabulary = null;
  let readPictures = $derived((manual?.pages ?? []).filter((p) => p.scanned).map((p) => p.number));

  /** Reads the pages that are pictures, `numbers`, one after another, until done or stopped. */
  async function readPicturePages(numbers) {
    if (!manual || ocr || !numbers.length) return;
    const forManual = opened;
    const controller = new AbortController();
    let stopped = false;
    stopReading = () => { stopped = true; controller.abort(); };
    error = '';
    ocr = { page: numbers[0], done: 0, of: numbers.length, status: 'Starting the reader (the first time takes a moment)' };
    const read = [];
    try {
      if (!recogniser) {
        const { startRecogniser } = await import('../../utils/manualOcr.js');
        recogniser = await startRecogniser();
      }
      // The words other profiles use, to mend a name read with a look-alike glyph (nameRepair.js).
      vocabulary ??= new Set((await import('../../generated/parameterVocabulary.json')).default);
      for (const number of numbers) {
        if (stopped || opened !== forManual) break;
        ocr = { ...ocr, page: number, status: `Reading page ${number}` };
        const source = manual.kind === 'pdf'
          ? (await renderPdfPageGray(manual.doc, number, { createCanvas: blankCanvas })).gray
          : pictures.get(number);
        if (!source) continue;
        const page = await readScannedPage(source, recogniser.engine, { signal: controller.signal });
        if (stopped || opened !== forManual) break;
        const url = await pictureUrl(shrinkGray(page.image, SHOWN_WIDTH));
        // The picture is the page now: its lines measured on it, and it shown in its place.
        const pages = manual.pages.map((p) => (p.number === number ? {
          ...p, scanned: true, width: page.width, height: page.height, lines: page.lines,
          picture: { url, angle: page.angle, scale: page.scale, curl: page.curl },
        } : p));
        manual = { ...manual, pages };
        pictures.delete(number);
        read.push(number);
        ocr = { ...ocr, done: ocr.done + 1 };
        refreshRows(read);
      }
    } catch (e) {
      if (e?.name !== 'AbortError') error = `The picture could not be read: ${e?.message ?? e}`;
    } finally {
      ocr = null;
      stopReading = null;
    }
  }

  /**
   * The rows again, with the pages just read from pictures in them. A row on any other page keeps
   * what was done to it here (ticked, renamed, its CC typed in).
   */
  function refreshRows(fresh) {
    const kept = new Map(rows.filter((r) => !fresh.includes(r.page)).map((r) => [r.key, $state.snapshot(r)]));
    const found = repairNames(scanNotes(findCandidates(manual.pages).rows, manual.pages), vocabulary);
    rows = found.map((r) => kept.get(r.key) ?? r);
    readFormat(manual.pages);
    if (!selectedKey || !rows.some((r) => r.key === selectedKey)) {
      const first = rows.find((r) => r.page === pageNumber) ?? rows[0];
      selectedKey = first?.key ?? null;
    }
  }

  /** The format read again: a message ticked or unticked here stays so, and a new one is ticked. */
  function readFormat(pages) {
    const before = $state.snapshot(chosenShapes);
    format = readMessageFormat(pages);
    checksumChoice = null;
    packChoice = null;
    asking = null;
    answers = {};
    litLine = null;
    chosenShapes = Object.fromEntries(format.shapes.map((sh) => [sh.id, before[sh.id] ?? true]));
    if (!format.shapes.some((sh) => sh.id === selectedShape)) selectedShape = null;
  }

  // --- What is shown ------------------------------------------------------------------------------

  let pageCount = $derived(manual?.pageCount ?? 0);
  let page = $derived(manual?.pages?.[pageNumber - 1] ?? null);
  let selected = $derived(rows.find((r) => r.key === selectedKey) ?? null);
  let pageRows = $derived(rows.filter((r) => r.page === pageNumber));
  let flaggedCount = $derived(rows.filter((r) => r.notes.length).length);
  let acceptedCount = $derived(rows.filter((r) => r.accepted).length);
  let ccCount = $derived(rows.filter((r) => r.accepted && r.cc != null).length);
  let pagesWithRows = $derived([...new Set(rows.map((r) => r.page))]);

  const matches = (row) => {
    if (show === 'cc' && row.cc == null) return false;
    if (show === 'name' && row.cc != null) return false;
    if (show === 'flagged' && !row.notes.length) return false;
    if (show === 'out' && row.accepted) return false;
    const q = search.trim().toLowerCase();
    return !q || `${row.name} ${row.group} ${row.cc ?? ''}`.toLowerCase().includes(q);
  };
  let listed = $derived((scope === 'page' ? pageRows : rows).filter(matches));

  function select(row, { scroll = true } = {}) {
    if (!row) return;
    selectedKey = row.key;
    pageNumber = row.page;
    if (scroll) scrollSelectedIntoView();
  }

  function goToPage(n) {
    const next = Math.min(Math.max(1, Math.round(Number(n) || 1)), pageCount || 1);
    pageNumber = next;
    const first = rows.find((r) => r.page === next);
    if (first && scope === 'page') selectedKey = first.key;
  }

  function nextPageWithRows(step) {
    const ordered = step > 0 ? pagesWithRows : [...pagesWithRows].reverse();
    const target = ordered.find((n) => (step > 0 ? n > pageNumber : n < pageNumber));
    if (target) goToPage(target);
  }

  let listEl = $state(null);
  let viewerEl = $state(null);
  function scrollSelectedIntoView() {
    queueMicrotask(() => {
      listEl?.querySelector('.mi-row.sel')?.scrollIntoView({ block: 'nearest' });
      viewerEl?.querySelector('.mi-hl.sel, .mi-tline.sel')?.scrollIntoView({ block: 'nearest' });
    });
  }

  function onListKey(event) {
    if (!listed.length) return;
    const at = listed.findIndex((r) => r.key === selectedKey);
    if (event.key === 'ArrowDown' || event.key === 'ArrowUp') {
      event.preventDefault();
      const next = listed[Math.min(listed.length - 1, Math.max(0, at + (event.key === 'ArrowDown' ? 1 : -1)))];
      select(next);
    } else if (event.key === ' ' && selected) {
      event.preventDefault();
      selected.accepted = !selected.accepted;
    } else if (event.key === 'Enter' && selected) {
      event.preventDefault();
      document.getElementById('mi-edit-name')?.focus();
    }
  }

  function tickShown(value) {
    for (const row of listed) row.accepted = value;
  }

  // --- Drawing the page ---------------------------------------------------------------------------

  let canvasEl = $state(null);
  let viewerWidth = $state(0);
  let renderTask = null;
  let drawn = $state('');
  $effect(() => {
    const doc = manual?.kind === 'pdf' && !page?.picture ? manual.doc : null;
    const number = pageNumber;
    const width = Math.max(200, Math.floor(viewerWidth) - 2);
    const canvas = canvasEl;
    if (!doc || !canvas || !shown || !viewerWidth) return;
    let cancelled = false;
    (async () => {
      try {
        renderTask?.cancel?.();
        const pdfPage = await doc.getPage(number);
        if (cancelled) return;
        const base = pdfPage.getViewport({ scale: 1 });
        const viewport = pdfPage.getViewport({ scale: width / base.width });
        const ratio = window.devicePixelRatio || 1;
        canvas.width = Math.floor(viewport.width * ratio);
        canvas.height = Math.floor(viewport.height * ratio);
        canvas.style.width = `${Math.floor(viewport.width)}px`;
        canvas.style.height = `${Math.floor(viewport.height)}px`;
        renderTask = pdfPage.render({ canvas, viewport, transform: ratio !== 1 ? [ratio, 0, 0, ratio, 0, 0] : null });
        await renderTask.promise;
        if (!cancelled) {
          drawn = `${number}`;
          scrollSelectedIntoView();
        }
      } catch (e) {
        if (e?.name !== 'RenderingCancelledException' && !cancelled) error = `Page ${number} could not be drawn: ${e?.message ?? e}`;
      }
    })();
    return () => { cancelled = true; };
  });

  const box = (row) => {
    if (!row.bbox || !page?.width) return null;
    const [x0, y0, x1, y1] = row.bbox;
    const pad = 2;
    return `left:${((x0 - pad) / page.width) * 100}%;top:${((y0 - pad) / page.height) * 100}%;`
      + `width:${((x1 - x0 + pad * 2) / page.width) * 100}%;height:${((y1 - y0 + pad * 2) / page.height) * 100}%`;
  };
  let rowsByLine = $derived(new Map(pageRows.map((r) => [r.line, r])));

  // --- The message format -------------------------------------------------------------------------

  let shapeCount = $derived(format?.shapes.length ?? 0);

  // Step 3: each part the manual explains in prose, as one decision with its proof
  // (utils/formatDecisions.js). The checksum chosen here is the one Add writes.
  let checksumChoice = $state(null);
  let valueShown = $state('printed');
  let valueLong = $state('');
  let packChoice = $state(null);
  let litLine = $state(null);
  let decision = $derived(format && shapeCount ? checksumDecision(format, { choice: checksumChoice, merged: merged ?? model }) : null);
  let shownDec = $derived(shownDecision(rows, { choice: valueShown }));
  let longDec = $derived(longDecision(rows, { choice: valueLong || null }));
  let dumpDec = $derived(format ? dumpDecision(format, { choice: packChoice, rows }) : null);
  let decided = $derived(format && decision ? { ...format, checksum: chosenChecksum(format, decision) } : format);
  const valuesChosen = () => ({ shown: valueShown !== 'sent', long: valueLong || null });
  // Asking Claude to read a part the manual explains in words this reader does not know
  // (utils/manualAsk.js), with the user's own key. The request is shown before it is sent, and only
  // Send sends it; the answer is a choice from the same list, then judged as any other choice is.
  let asking = $state(null);
  let answers = $state({});
  let apiKey = $state(storedKey());
  let keepKey = $state(!!storedKey());
  let sending = $state(false);
  function openAsk(part, options) {
    const request = askRequest(part, { pages: manual?.pages ?? [], format, options });
    asking = request ? { part, request } : { part, request: null };
  }
  async function sendAsk() {
    if (!asking?.request || sending) return;
    storeKey(keepKey ? apiKey : '');
    sending = true;
    const { part, request } = asking;
    const out = await askClaude(request, { apiKey, client: globalThis.__claudeClient ?? null });
    sending = false;
    answers = { ...answers, [part]: out };
    if (out.ok && out.choice !== 'none-fits') {
      if (part === 'checksum') checksumChoice = out.choice;
      if (part === 'packing') packChoice = out.choice;
    }
    if (out.ok) asking = null;
  }
  const VERDICT_WORDS = { proved: 'proved', contradicted: 'the manual disagrees with itself', words: 'from the manual\'s words', unknown: 'not said', read: 'read from the tables', open: 'yours to choose', chosen: 'chosen' };
  const byteHex = (n) => (n == null ? '?' : n.toString(16).toUpperCase().padStart(2, '0'));
  /** Light one line of the manual: go to its page, and mark it on the text or the picture. */
  function showLine(pageNo, lineNo) {
    selectedShape = null;
    const lines = manual?.pages?.find((pg) => pg.number === pageNo)?.lines ?? [];
    litLine = { page: pageNo, line: lineNo, bbox: lines.find((l) => l.line === lineNo)?.bbox ?? null };
    if (pageNo !== pageNumber) goToPage(pageNo);
    setTimeout(() => {
      const lit = viewerEl?.querySelector('.mi-hl.fmt, .mi-tline.fmt');
      if (!lit) return;
      const offset = lit.getBoundingClientRect().top - viewerEl.getBoundingClientRect().top;
      if (offset < 0 || offset > viewerEl.clientHeight - 40) viewerEl.scrollTop += offset - 40;
    }, 50);
  }

  let plan = $derived(decided && shapeCount ? formatPlan(merged ?? model, decided) : null);
  let shapeShown = $derived(plan?.shapes.find((p) => p.shape.id === selectedShape) ?? null);
  // The selected message's lines, lit on a page of text.
  let formatLines = $derived(view === 'format' && shapeShown?.shape.page === pageNumber
    ? new Set(Array.from({ length: Math.max(1, (shapeShown.shape.lastLine ?? shapeShown.shape.line) - shapeShown.shape.line + 1) }, (_, k) => shapeShown.shape.line + k))
    : view === 'format' && !shapeShown && litLine?.page === pageNumber ? new Set([litLine.line]) : new Set());
  let toAdd = $derived((plan?.shapes ?? []).filter((p) => p.status !== 'same' && chosenShapes[p.shape.id]).length);
  let dumpsToAdd = $derived((plan?.dumps ?? []).filter((d) => d.status === 'add' && chosenShapes[d.dump.shape]).length);
  /** A list read as a sentence: a, b and c. */
  const inWords = (parts) => (parts.length > 1 ? `${parts.slice(0, -1).join(', ')} and ${parts.at(-1)}` : parts[0] ?? '');
  let idsToSet = $derived(takeIds ? Object.values(plan?.ids ?? {}).filter((e) => e.status === 'add').length : 0);
  const hex = (bytes) => (bytes ?? []).map((b) => b.toString(16).toUpperCase().padStart(2, '0')).join(' ');
  const ID_NAMES = { manufacturerId: 'Manufacturer', modelId: 'Model ID', deviceId: 'Device ID' };
  const kindOf = (sh) => (sh.request ? 'request' : sh.template.includes('$encodedValue') ? (sh.template.includes('$size') || !sh.template.includes('$address') ? 'dump' : 'change') : 'message');

  function selectShape(p) {
    selectedShape = p.shape.id;
    litLine = null;
    if (p.shape.page !== pageNumber) goToPage(p.shape.page);
    // Only the page scrolls to it, not the screen around it.
    setTimeout(() => {
      const lit = viewerEl?.querySelector('.mi-hl.fmt, .mi-tline.fmt');
      if (!lit) return;
      const offset = lit.getBoundingClientRect().top - viewerEl.getBoundingClientRect().top;
      if (offset < 0 || offset > viewerEl.clientHeight - 40) viewerEl.scrollTop += offset - 40;
    }, 50);
  }

  function addFormat() {
    const chosen = Object.entries($state.snapshot(chosenShapes)).filter(([, on]) => on).map(([id]) => id);
    const out = formatToModel($state.snapshot(model), merged ?? model, decided, {
      chosen, ids: takeIds, source: { file: fileName, sha256, title: manual?.title || label }, packOrder: chosenPacking(dumpDec),
    });
    if (!out.ok) {
      result = { ok: false, text: `The model did not validate: ${out.errors.slice(0, 3).join('; ')}` };
      return;
    }
    onAdopt?.(out.model, { stay: true });
    const parts = [];
    if (out.added) parts.push(`${out.added} message ${out.added === 1 ? 'shape' : 'shapes'}`);
    if (out.dumps) parts.push(`${out.dumps} ${out.dumps === 1 ? 'dump' : 'dumps'}`);
    if (idsToSet) parts.push(`${idsToSet === 1 ? 'an ID' : `${idsToSet} IDs`}`);
    result = {
      ok: true,
      format: true,
      text: `${parts.length ? `Added ${inWords(parts)} to this profile, marked unconfirmed` : 'Nothing new to add'}${out.same ? `; ${out.same} the profile already has` : ''}.${linkedText(out.linked, out.model)} Ctrl+Z undoes it.`,
    };
  }

  // --- Editing the selected row -------------------------------------------------------------------

  const optionsText = (row) => (row?.options ?? []).map((o) => `${o.wire}: ${o.label}`).join('\n');
  const rangeText = (row) => (row?.range ? `${row.range.min}-${row.range.max}` : '');

  function setCc(value) {
    if (!selected) return;
    const text = String(value).trim();
    const n = Number(text);
    selected.cc = text === '' ? null : Number.isInteger(n) && n >= 0 && n <= 127 ? n : selected.cc;
    selected.kind = selected.cc == null ? 'name' : 'cc';
  }
  function setRange(value) {
    if (!selected) return;
    selected.range = String(value).trim() ? (readRange(value) ?? selected.range) : null;
  }
  function setOptions(value) {
    if (!selected) return;
    const lines = String(value).split('\n').map((l) => l.trim()).filter(Boolean);
    selected.options = lines.length ? lines.flatMap((l) => readOptions(l, { minimum: 1 }) ?? []) : null;
  }

  const summaryOf = (row) => {
    if ((row.options?.length ?? 0) >= 2) return `${row.options.length} options`;
    if (row.range) return `${row.range.min}–${row.range.max}`;
    return '';
  };

  // --- Into the profile ---------------------------------------------------------------------------

  let modelParamCount = $derived(Object.values(model?.scopes ?? {}).reduce((n, s) => n + (s.parameters?.length ?? 0), 0));
  const source = () => ({ label, file: fileName, sha256, title: manual?.title ?? '' });

  /** The dumps a profile's manual-read layouts are in, by name. */
  function dumpsText(next) {
    const names = (next?.dumps ?? []).filter((d) => d.manualTable).map((d) => d.name ?? d.id);
    return names.length === 1 ? `the ${names[0]} dump` : `its dumps (${names.join(', ')})`;
  }

  /** How many address map parameters now send, and through which message. */
  function linkedText(linked, next) {
    if (!linked) return '';
    const shape = changeShape({ messageShapes: [...(next?.messageShapes ?? []), ...(merged?.messageShapes ?? [])] });
    return ` ${linked} ${linked === 1 ? 'parameter' : 'parameters'} from the address map now send${linked === 1 ? 's' : ''} through ${shape?.id ?? 'the change message'}, unconfirmed.`;
  }

  function startFromThese() {
    const out = candidatesToModel($state.snapshot(rows), { ...source(), values: valuesChosen() });
    if (!out.ok) {
      result = { ok: false, text: `The model did not validate: ${out.errors.slice(0, 3).join('; ')}` };
      return;
    }
    onAdopt?.(out.profile, { stay: true });
    const count = Object.values(out.profile.scopes).reduce((n, scope) => n + scope.parameters.length, 0);
    result = { ok: true, text: `Started the profile from ${count} parameters. Ctrl+Z undoes it.`, summary: out.summary };
  }

  function addToProfile() {
    const out = addCandidatesToModel($state.snapshot(model), $state.snapshot(rows), source(), { merged: merged ? $state.snapshot(merged) : null, values: valuesChosen() });
    if (!out.ok) {
      result = { ok: false, text: `The model did not validate: ${out.errors.slice(0, 3).join('; ')}` };
      return;
    }
    onAdopt?.(out.model, { stay: true });
    result = {
      ok: true,
      text: `Added ${out.added} parameters to this profile${out.skipped ? `; ${out.skipped} it already has by name were left as they were` : ''}.${linkedText(out.linked, out.model)}${out.laid ? ` ${out.laid} placed in ${dumpsText(out.model)}.` : ''} Ctrl+Z undoes it.`,
    };
  }
</script>

<div class="shead"><h1>From the manual</h1></div>
<p class="sub">Everything read from a manual stays <b>unverified</b> until the synth confirms it.</p>

<div
  class={['mi-drop', dragging && 'over']}
  role="region" aria-label="Open a manual"
  ondragover={(e) => { e.preventDefault(); dragging = true; }}
  ondragleave={() => { dragging = false; }}
  ondrop={drop}
>
  <label class="asbtn primary mi-open">
    {manual ? 'Open another manual…' : 'Open a manual…'}
    <input type="file" accept={['.pdf', '.txt', ...SCAN_EXTENSIONS, 'application/pdf', 'text/plain'].join(',')} multiple hidden onchange={pick} />
  </label>
  <span class="mi-hint">A PDF (with text, or scanned), a plain-text transcription, or photographs of the pages. Or drop them here.</span>
  {#if manual}
    <span class="mi-file" title={sha256 ? `SHA-256 ${sha256}` : ''}>{fileName} · {pageCount} {pageCount === 1 ? 'page' : 'pages'}</span>
  {/if}
</div>

{#if reading}
  <div class="placeholder">Reading{reading.of ? ` page ${reading.page} of ${reading.of}` : ''}…</div>
{/if}
{#if error}
  <div class="note warn"><span>!</span><div>{error}</div></div>
{/if}

{#if manual && !reading}
  {#if ocr}
    <div class="note mi-ocr" role="status"><span>⟳</span><div>
      <b>{ocr.status}…</b> {ocr.of > 1 ? `${ocr.done} of ${ocr.of} pages read.` : ''}
      <button class="mi-stop" onclick={() => stopReading?.()}>Stop</button>
    </div></div>
  {:else if unreadPictures.length}
    <div class="note warn mi-pictures"><span>!</span><div>
      <b>{unreadPictures.length === pageCount ? (pageCount === 1 ? 'This page is a picture' : `All ${pageCount} pages are pictures`) : `${unreadPictures.length} of ${pageCount} pages are pictures`} with no text</b>{readPictures.length ? ' still unread' : ''} (a scan or a photograph).
      {#if manual.kind === 'pdf' && unreadPictures.length === pageCount}Many scanned manuals carry a text layer from whoever archived them; this one does not.{/if}
      They can be read from the picture, a few seconds a page, on this computer: nothing is sent anywhere. Read only the pages with the chart on them: give their first and last page below.
      <div class="mi-readbtns">
        {#if page?.imageOnly && !page.scanned}<button class="asbtn primary" onclick={() => readPicturePages([pageNumber])}>Read page {pageNumber} from the picture</button>{/if}
        {#if unreadPictures.length > 1}
          <span class="mi-range">
            Pages <input class="mi-pageno mi-from-page" type="number" min="1" max={pageCount} value={rangeStart} onchange={(e) => { rangeFrom = pageIn(e.currentTarget.value); }} aria-label="Read from page" />
            to <input class="mi-pageno mi-to-page" type="number" min="1" max={pageCount} value={rangeEnd} onchange={(e) => { rangeTo = pageIn(e.currentTarget.value); }} aria-label="Read to page" />
            <button class="asbtn mi-read-range" disabled={!unreadInRange.length} onclick={() => readPicturePages(unreadInRange)}>Read {unreadInRange.length === 1 ? `page ${unreadInRange[0]}` : `these ${unreadInRange.length} pages`}</button>
          </span>
        {/if}
        {#if unreadPictures.length > 1 || !(page?.imageOnly && !page.scanned)}<button class="asbtn" onclick={() => readPicturePages(unreadPictures)}>Read {unreadPictures.length === 1 ? `page ${unreadPictures[0]}` : `all ${unreadPictures.length} picture pages`}</button>{/if}
      </div>
    </div></div>
  {/if}
  {#if readPictures.length && !ocr}
    <div class="note mi-picnote"><span>ⓘ</span><div>
      <b>{readPictures.length === 1 ? `Page ${readPictures[0]} was` : `${readPictures.length} pages were`} read from a picture.</b>
      Check each row against the page: the words the reader was unsure of are flagged, and a number it could not read the same way twice is left out rather than guessed. A name can still be misread with confidence, so read the names.
    </div></div>
  {/if}
  {#if !rows.length && view === 'rows'}
    <div class="note"><span>ⓘ</span><div>No parameter rows were found. The reader looks for a control change chart (a CC number beside a name), and for tables of names with a range or options beside them.</div></div>
  {/if}

  <div class="mi-bar">
    {#if shapeCount}
      <div class="mi-seg mi-view" role="group" aria-label="What to review">
        <button class={view === 'rows' && 'on'} onclick={() => { view = 'rows'; result = null; }}>Parameters</button>
        <button class={['mi-view-format', view === 'format' && 'on']} onclick={() => { view = 'format'; result = null; }}>Message format <b>{shapeCount}</b></button>
      </div>
    {/if}
    {#if view === 'rows'}
    <span class="tag"><b>{rows.length}</b> rows read</span>
    <span class="tag"><b>{acceptedCount}</b> ticked</span>
    <span class="tag"><b>{ccCount}</b> with a CC</span>
    {#if flaggedCount}<button class={['tag', 'mi-tagbtn', show === 'flagged' && 'on']} onclick={() => { show = show === 'flagged' ? 'all' : 'flagged'; scope = 'all'; }}><b>{flaggedCount}</b> to check</button>{/if}
    {/if}
  </div>

  <div class="mi-review">
    <!-- The page -->
    <div class="mi-pagecol">
      <div class="mi-pagebar">
        <button class="mi-nav" onclick={() => goToPage(pageNumber - 1)} disabled={pageNumber <= 1} aria-label="Previous page">‹</button>
        <span>Page <input class="mi-pageno" type="number" min="1" max={pageCount} value={pageNumber} onchange={(e) => goToPage(e.currentTarget.value)} aria-label="Page" /> of {pageCount}</span>
        <button class="mi-nav" onclick={() => goToPage(pageNumber + 1)} disabled={pageNumber >= pageCount} aria-label="Next page">›</button>
        <span class="spacer"></span>
        <button class="mi-nav wide" onclick={() => nextPageWithRows(-1)} title="The previous page with rows on it">‹ rows</button>
        <button class="mi-nav wide" onclick={() => nextPageWithRows(1)} title="The next page with rows on it">rows ›</button>
      </div>
      <div class="mi-viewer" bind:this={viewerEl} bind:clientWidth={viewerWidth}>
        {#if page?.picture || page?.preview}
          <div class="mi-sheet">
            <img class="mi-pic" src={page.picture?.url ?? page.preview} alt={`Page ${pageNumber}`} style={`width:${Math.max(200, Math.floor(viewerWidth) - 2)}px`} />
            {#if page.picture && view === 'format'}
              {@render shapeBox()}
            {:else if page.picture}
              {#each pageRows as row (row.key)}
                {#if box(row)}
                  <button
                    class={['mi-hl', row.key === selectedKey && 'sel', !row.accepted && 'out', row.notes.length && 'doubt']}
                    style={box(row)}
                    title={`${row.name}${row.cc != null ? ` · CC ${row.cc}` : ''}`}
                    aria-label={`Row ${row.name}`}
                    onclick={() => select(row, { scroll: false })}
                  ></button>
                {/if}
              {/each}
            {/if}
          </div>
          {#if page.picture}<div class="mi-pagenote dim">Read from the picture{page.picture.angle ? `, straightened by ${Math.abs(page.picture.angle).toFixed(1)}°` : ''}{page.picture.curl ? `${page.picture.angle ? ' and' : ','} flattened where the page bowed` : ''}. This is the page as the reader saw it.</div>
          {:else}<div class="mi-pagenote">A picture, not read yet.</div>{/if}
        {:else if manual.kind === 'pdf'}
          <div class="mi-sheet">
            <canvas bind:this={canvasEl}></canvas>
            {#if drawn === `${pageNumber}` && view === 'format'}
              {@render shapeBox()}
            {:else if drawn === `${pageNumber}`}
              {#each pageRows as row (row.key)}
                {#if box(row)}
                  <button
                    class={['mi-hl', row.key === selectedKey && 'sel', !row.accepted && 'out', row.notes.length && 'doubt']}
                    style={box(row)}
                    title={`${row.name}${row.cc != null ? ` · CC ${row.cc}` : ''}`}
                    aria-label={`Row ${row.name}`}
                    onclick={() => select(row, { scroll: false })}
                  ></button>
                {/if}
              {/each}
            {/if}
          </div>
          {#if page?.imageOnly}<div class="mi-pagenote">No text on this page: a picture, not read yet.</div>{/if}
        {:else}
          <div class="mi-text">
            {#each page?.lines ?? [] as line (line.line)}
              {@const row = rowsByLine.get(line.line)}
              {#if view === 'format'}
                <div class={['mi-tline', formatLines.has(line.line) && 'fmt']}><span class="ln">{line.line}</span>{line.text}</div>
              {:else if row}
                <button
                  class={['mi-tline', 'hit', row.key === selectedKey && 'sel', !row.accepted && 'out']}
                  onclick={() => select(row, { scroll: false })}
                ><span class="ln">{line.line}</span>{line.text}</button>
              {:else}
                <div class="mi-tline"><span class="ln">{line.line}</span>{line.text}</div>
              {/if}
            {/each}
          </div>
        {/if}
      </div>
    </div>

    <!-- What was read -->
    {#if view === 'format' && plan}
    <div class="mi-rowscol mi-format">
      <div class="mi-fmt-ids">
        {#if format.manufacturer}<div class="mi-fmt-id"><span>Maker</span><b>{format.manufacturer.name}</b><code>{hex(format.manufacturer.bytes)}</code>{@render idStatus(plan.ids.manufacturerId)}</div>{/if}
        {#if plan.ids.modelId.value}<div class="mi-fmt-id"><span>Model ID</span><code>{plan.ids.modelId.value}</code>{@render idStatus(plan.ids.modelId)}</div>{/if}
        {#if plan.ids.deviceId.value}<div class="mi-fmt-id"><span>Device ID</span><code>{plan.ids.deviceId.value}</code><i>the channel goes in the low digit</i>{@render idStatus(plan.ids.deviceId)}</div>{/if}
        {#if format.addressBytes}<div class="mi-fmt-id"><span>Address</span><b>{format.addressBytes} {format.addressBytes === 1 ? 'byte' : 'bytes'}</b></div>{/if}
        {#if Object.values(plan.ids).some((e) => e.status === 'add')}
          <label class="mi-use"><input type="checkbox" bind:checked={takeIds} /> Set the IDs this profile does not have yet</label>
        {/if}
      </div>
      {@render decisions()}
      <div class="mi-list mi-shapes" aria-label="Messages read from the manual">
        {#each plan.shapes as p (p.shape.id)}
          <div class={['mi-shape', selectedShape === p.shape.id && 'sel', p.status === 'same' && 'same', !chosenShapes[p.shape.id] && p.status !== 'same' && 'out']}
            role="button" tabindex="0" onclick={() => selectShape(p)} onkeydown={(e) => { if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); selectShape(p); } }}>
            <div class="mi-shape-head">
              {#if p.status === 'same'}<span class="mi-have" title={`The profile already has this message as ${p.with}`}>✓</span>
              {:else}<input type="checkbox" bind:checked={chosenShapes[p.shape.id]} onclick={(e) => e.stopPropagation()} aria-label={`Add ${p.shape.id}`} />{/if}
              <b class="mi-shape-id">{p.shape.id}</b>
              <span class="mi-kind">{kindOf(p.shape)}</span>
              {#if p.shape.commandName}<span class="mi-shape-name">{p.shape.commandName}</span>{/if}
              <span class="mi-pg">p.{p.shape.page}</span>
            </div>
            <code class="mi-tokens">{#each p.template as t, k (k)}<span class={t.startsWith('$') ? 'var' : 'lit'}>{t}</span>{/each}</code>
            {#if shapeChecksum(p.shape, decided.checksum)}{@const c = shapeChecksum(p.shape, decided.checksum)}<div class="mi-shape-note">Checksum over {c.from} to {c.to}</div>{/if}
            {#if p.status === 'same'}<div class="mi-shape-note">The profile already has this as <b>{p.with}</b>.</div>
            {:else if p.status === 'clash'}<div class="mi-shape-note warn">The profile's <b>{p.with}</b> is built differently: this one is added beside it.</div>{/if}
            {#if p.shape.differs}<div class="mi-shape-note warn">The manual prints this message differently elsewhere on p.{p.shape.differs.page ?? p.shape.page}: check which is right.</div>{/if}
          </div>
        {/each}
        {#if format.otherModels?.length}<div class="mi-empty">{format.otherModels.length} {format.otherModels.length === 1 ? 'message' : 'messages'} for another model ID left out.</div>{/if}
      </div>
    </div>
    {:else}
    <div class="mi-rowscol">
      <div class="mi-filters">
        <div class="mi-seg" role="group" aria-label="Which rows">
          <button class={scope === 'page' && 'on'} onclick={() => { scope = 'page'; }}>This page</button>
          <button class={scope === 'all' && 'on'} onclick={() => { scope = 'all'; }}>All pages</button>
        </div>
        <select bind:value={show} aria-label="Show">
          <option value="all">Every row</option>
          <option value="cc">With a CC</option>
          <option value="name">Names only</option>
          <option value="flagged">To check</option>
          <option value="out">Left out</option>
        </select>
        <input class="mi-search" type="search" placeholder="Find a name" bind:value={search} aria-label="Find a name" />
      </div>
      <div class="mi-bulk">
        <span>{listed.length} shown</span>
        <button onclick={() => tickShown(true)} disabled={!listed.length}>Tick all shown</button>
        <button onclick={() => tickShown(false)} disabled={!listed.length}>Untick all shown</button>
      </div>

      <div class="mi-list" role="listbox" tabindex="0" aria-label="Rows read from the manual"
        aria-activedescendant={selectedKey ? `mi-row-${selectedKey}` : undefined}
        bind:this={listEl} onkeydown={onListKey}>
        {#each listed.slice(0, LIST_LIMIT) as row (row.key)}
          <div
            id={`mi-row-${row.key}`}
            class={['mi-row', row.key === selectedKey && 'sel', !row.accepted && 'out']}
            role="option" aria-selected={row.key === selectedKey} tabindex="-1"
            onclick={() => select(row)}
            onkeydown={() => {}}
          >
            <input type="checkbox" bind:checked={row.accepted} onclick={(e) => e.stopPropagation()} aria-label={`Use ${row.name}`} />
            <span class={['mi-cc', row.cc == null && !row.address && !row.dump && 'none']}>{row.cc != null ? `CC ${row.cc}`
              : row.address ? row.address.bytes.map((b) => b.toString(16).toUpperCase().padStart(2, '0')).join(' ')
                : row.dump ? `byte ${row.dump.offset}${row.dump.bits ? ` b${row.dump.bits.to === row.dump.bits.from ? row.dump.bits.from : `${row.dump.bits.from}–${row.dump.bits.to}`}` : ''}` : 'name'}</span>
            <span class="mi-name">{row.name}{#if row.group}<span class="mi-group">{row.group}</span>{/if}</span>
            <span class="mi-sum">{summaryOf(row)}</span>
            {#if row.notes.length}<span class="mi-doubt" title={row.notes.join('\n')}>!</span>{/if}
            {#if scope === 'all'}<span class="mi-pg">p.{row.page}</span>{/if}
          </div>
        {:else}
          <div class="mi-empty">{rows.length ? 'No rows here match.' : 'Nothing read.'}</div>
        {/each}
        {#if listed.length > LIST_LIMIT}
          <div class="mi-empty">{listed.length - LIST_LIMIT} more: narrow the list with the filters or a name.</div>
        {/if}
      </div>

      {#if selected}
        <div class="mi-edit">
          <div class="mi-from">Read from {selected.scanned ? 'the picture of ' : ''}page {selected.page}, line {selected.line}{#if selected.table}{` · ${selected.table}`}{/if}</div>
          {#if selected.dump}<div class="mi-from mi-place">Byte {selected.dump.offset}{selected.dump.size ? ` and ${selected.dump.offset + 1}` : ''}{selected.dump.bits ? `, bits ${selected.dump.bits.from} to ${selected.dump.bits.to}` : ''} of the dump's data{selected.nrpn != null ? ` · NRPN ${selected.nrpn}` : ''}</div>{/if}
          <div class="mi-raw" title="The line as the manual prints it">{selected.text}</div>
          <div class="mi-grid">
            <label>Name<input id="mi-edit-name" bind:value={selected.name} /></label>
            <label>Group<input bind:value={selected.group} /></label>
            <label>CC<input inputmode="numeric" value={selected.cc ?? ''} placeholder="none" onchange={(e) => setCc(e.currentTarget.value)} /></label>
            <label>Range<input value={rangeText(selected)} placeholder="0-127" onchange={(e) => setRange(e.currentTarget.value)} /></label>
          </div>
          <label class="mi-opts">Options, one a line (value: label)
            <textarea rows="3" value={optionsText(selected)} onchange={(e) => setOptions(e.currentTarget.value)}></textarea>
          </label>
          <label class="mi-use"><input type="checkbox" bind:checked={selected.accepted} /> Use this row</label>
          {#if selected.notes.length}
            <ul class="mi-notes">{#each selected.notes as note, i (i)}<li>{note}</li>{/each}</ul>
          {/if}
        </div>
      {/if}
    </div>
    {/if}
  </div>

  <div class="mi-finish">
    {#if view === 'format'}
      <button class="asbtn primary mi-add-format" onclick={addFormat} disabled={!toAdd && !idsToSet && !dumpsToAdd}>
        {toAdd || idsToSet || dumpsToAdd ? `Add ${inWords([toAdd && `${toAdd} ${toAdd === 1 ? 'message' : 'messages'}`, dumpsToAdd && `${dumpsToAdd} ${dumpsToAdd === 1 ? 'dump' : 'dumps'}`, idsToSet && (idsToSet === 1 ? 'an ID' : `${idsToSet} IDs`)].filter(Boolean))} to this profile` : 'The profile has all of this'}
      </button>
    {:else}
    <label class="mi-label">Device<input bind:value={label} placeholder="The synth's name" /></label>
    {#if !model || modelParamCount === 0}
      <button class="asbtn primary" onclick={startFromThese} disabled={!acceptedCount}>Start the profile from {acceptedCount} parameters</button>
    {:else}
      <button class="asbtn primary" onclick={addToProfile} disabled={!acceptedCount}>Add {acceptedCount} to this profile</button>
      <button class="asbtn" onclick={startFromThese} disabled={!acceptedCount} title="Replaces the profile's parameters with these (Ctrl+Z undoes it)">Replace the profile with these</button>
    {/if}
    {/if}
  </div>
  {#if result}
    <div class={['note', !result.ok && 'warn']}><span>{result.ok ? '✓' : '!'}</span><div>
      {result.text}
      {#if result.summary}
        <div class="mi-came"><b>Came through:</b> {result.summary.cameThrough.join(' · ')}</div>
        <div class="mi-came"><b>Needs you:</b> {result.summary.needsYou.join(' · ')}</div>
      {/if}
      {#if result.ok && onVerify && result.format}
        <!-- Step 2: the synth answers a message built from the format, or it stays a guess. -->
        <div class="mi-came"><button class="asbtn primary mi-verify" onclick={() => onVerify()}>Check it on the synth</button>
          Capture asks the synth with one of these messages, and its answer confirms them.</div>
      {:else if result.ok && onVerify}
        <!-- S3: import, then verify, then done, rather than import and hope. -->
        <div class="mi-came"><button class="asbtn primary mi-verify" onclick={() => onVerify()}>Check them on the synth</button>
          Move each control on the hardware and Capture confirms its controller, or finds it.</div>
      {/if}
    </div></div>
  {/if}
{:else if !reading}
  <div class="note"><span>ⓘ</span><div>
    <b>What this reads:</b> the text a PDF carries (one made by a word processor, or a scan somebody already ran through OCR), plain-text transcriptions, and pictures of pages: a scanned PDF or photographs, read on this computer when you ask.
    It finds control change charts and tables of parameters, and takes their <b>names, groups, option labels and CC numbers</b>,
    and from a SysEx address table <b>its addresses, as candidates</b>: checked against the column's order, left out where that cannot vouch for them, and confirmed by a dump from the device.
    Where the manual explains how its SysEx messages are built, it reads <b>the message format</b> too: the IDs, each message's bytes, and the checksum, tried against the manual's own examples where it prints any.
    It reads <b>no encodings</b>: those come from the hardware.
  </div></div>
{/if}

{#snippet shapeBox()}
  {#if shapeShown?.shape.page === pageNumber && shapeShown.shape.bbox && box(shapeShown.shape)}
    <div class="mi-hl sel fmt" style={box(shapeShown.shape)} title={shapeShown.shape.id}></div>
  {:else if !shapeShown && litLine?.page === pageNumber && litLine.bbox && box(litLine)}
    <div class="mi-hl sel fmt" style={box(litLine)}></div>
  {/if}
{/snippet}

{#snippet lineLink(page, line, text)}
  <button class="mi-said" onclick={() => showLine(page, line)} title="Show it on the page"><span class="mi-pg">p.{page}</span> {text}</button>
{/snippet}

{#snippet decisions()}
  <div class="mi-decisions" aria-label="How the manual builds its messages">
    {#if decision}
      <section class={['mi-dec', 'mi-dec-checksum', decision.verdict]}>
        <div class="mi-dec-head"><b>Checksum</b><span class={['mi-verdict', decision.verdict]}>{decision.verdict === 'proved' ? '✓ ' : decision.verdict === 'contradicted' ? '✗ ' : ''}{VERDICT_WORDS[decision.verdict]}</span></div>
        <select class="mi-dec-pick" value={decision.chosen?.key ?? ''} onchange={(e) => { checksumChoice = e.currentTarget.value || null; }} aria-label="Checksum">
          {#if !decision.chosen}<option value="">Not decided</option>{/if}
          {#each decision.options as o (o.key)}<option value={o.key}>{o.label}{o.of ? ` (${o.fits} of ${o.of} examples)` : ''}</option>{/each}
        </select>
        {#if decision.words.length}
          <div class="mi-dec-said">The manual says:
            {#each decision.words as w (`${w.page}:${w.line}`)}{@render lineLink(w.page, w.line, w.text)}{/each}
          </div>
        {/if}
        <ul class="mi-dec-ev">
          {#if decision.drawnWithout}<li class="ok">✓ None of the messages the manual draws has a checksum byte.</li>{/if}
          {#each decision.evidence.filter((e) => e.ok !== null) as e (`${e.page}:${e.line}`)}
            <li class={e.ok ? 'ok' : 'no'}>{e.ok ? '✓' : '✗'} {e.ok ? `Gives ${byteHex(e.computed)}, the checksum printed in the ${e.shape} example` : `Gives ${byteHex(e.computed)}; the ${e.shape} example prints ${byteHex(e.given)}`}
              {@render lineLink(e.page, e.line, e.text)}</li>
          {/each}
          {#each decision.synth as id (id)}<li class="ok">✓ The synth's own {id} messages fit it (confirmed in Capture).</li>{/each}
          {#if !decision.tested && !decision.synth.length && !decision.drawnWithout}<li class="none">No example message to test it by. Capture's message format check proves it on the synth.</li>{/if}
          {#if decision.closest}<li class="no">The nearest that fits: {decision.closest.label}, {decision.closest.fits} of {decision.closest.of} examples.
            <button class="mi-dec-use" onclick={() => { checksumChoice = decision.closest.key; }}>Use it</button></li>{/if}
          {#if decision.fitAll.length > 1}<li class="none">{decision.fitAll.length} answers fit every example: a message the synth sends tells them apart.</li>{/if}
        </ul>
        {@render askPart('checksum', decision.verdict !== 'proved', decision.options)}
      </section>
    {/if}
    {#if shownDec.count}
      <section class={['mi-dec', 'mi-dec-shown', shownDec.verdict]}>
        <div class="mi-dec-head"><b>Values the synth shows</b><span class="mi-verdict read">{shownDec.count} {shownDec.count === 1 ? 'row' : 'rows'}, {VERDICT_WORDS[shownDec.verdict]}</span></div>
        <select class="mi-dec-pick" bind:value={valueShown} aria-label="Values the synth shows">
          {#each shownDec.options as o (o.key)}<option value={o.key}>{o.label}</option>{/each}
        </select>
        <ul class="mi-dec-ev">
          {#each shownDec.evidence as g (g.key)}
            <li class="ok">{g.count} show {g.says}: {#each g.rows as r, k (k)}{k ? '; ' : ''}<button class="mi-said inline" onclick={() => showLine(r.page, r.line)}>{r.name} {r.sent} shows {r.shown}</button>{/each}</li>
          {/each}
        </ul>
      </section>
    {/if}
    {#if dumpDec?.count}
      <section class={['mi-dec', 'mi-dec-dumps', dumpDec.verdict]}>
        <div class="mi-dec-head"><b>Dumps</b><span class={['mi-verdict', dumpDec.verdict]}>{dumpDec.verdict === 'proved' ? '✓ ' : dumpDec.verdict === 'contradicted' ? '✗ ' : ''}{dumpDec.verdict === 'proved' ? 'packing proved by the manual\'s counts' : VERDICT_WORDS[dumpDec.verdict]}</span></div>
        {#if dumpDec.options.length > 1}
          <select class="mi-dec-pick" value={dumpDec.chosen} onchange={(e) => { packChoice = e.currentTarget.value; }} aria-label="Dump packing">
            {#each dumpDec.options as o (o.key)}<option value={o.key}>{o.label}</option>{/each}
          </select>
        {/if}
        {#if dumpDec.words.length}
          <div class="mi-dec-said">The manual says:
            {#each dumpDec.words as w (`${w.page}:${w.line}`)}{@render lineLink(w.page, w.line, w.text)}{/each}
          </div>
        {/if}
        <ul class="mi-dec-ev">
          {#each dumpDec.counts as c (`${c.page}:${c.line}`)}
            <li class={c.fits ? 'ok' : 'no'}>{c.fits ? '✓' : '✗'} {c.unpacked} bytes {c.fits ? `are ${c.packed} packed seven in eight: ${c.groups} groups of eight${c.rest ? `, and ${c.rest + 1} bytes for the last ${c.rest}` : ''}` : `would be ${c.groups * 8 + (c.rest ? c.rest + 1 : 0)} packed seven in eight, not ${c.packed}`}.
              {@render lineLink(c.page, c.line, c.text)}</li>
          {/each}
          {#if dumpDec.diagram}<li class={dumpDec.chosen === dumpDec.diagram.order ? 'ok' : 'no'}>{dumpDec.chosen === dumpDec.diagram.order ? '✓' : '✗'} The diagram of the eighth byte puts the first byte's top bit {dumpDec.diagram.order === 'msb-low-first' ? 'lowest' : 'highest'}.
            {@render lineLink(dumpDec.diagram.page, dumpDec.diagram.line, dumpDec.diagram.text)}</li>{/if}
          {#if dumpDec.chosen !== 'none'}<li class="none">A dump from the synth, in Capture, proves the order.</li>{/if}
          {#each dumpDec.dumps as d (d.id)}
            {@const st = plan?.dumps?.find((x) => x.dump.id === d.id)?.status}
            <li class={['mi-dump', st === 'bank' || !d.table ? 'none' : 'ok']}>
              <b>{d.name}</b> ({d.shape}){d.payload.size != null ? `: data from byte ${d.payload.offset}, ${d.payload.size} bytes` : ''}{d.wire != null && d.packed && dumpDec.chosen !== 'none' ? `, ${d.wire} sent` : ''}{d.checksum ? `, checksum after it` : ''}{d.request ? `, asked for with ${d.request}` : ''}.
              {#if d.table}{d.laid} {d.laid === 1 ? 'value' : 'values'} laid out from <button class="mi-said inline" onclick={() => showLine(d.table.page, d.table.line)}>{d.table.title || `the table on page ${d.table.page}`}</button>.{/if}
              {#if st === 'same'} The profile already has it.{:else if st === 'bank'} A bank of programs: not added.{/if}
              {#each d.evidence as e, k (k)}<span class={['mi-dump-ev', e.ok ? 'ok' : 'no']}>{e.ok ? '✓' : '✗'} {e.text}</span>{/each}
              {#each d.notes as n, k (k)}<span class="mi-dump-ev none">{n}</span>{/each}
            </li>
          {/each}
        </ul>
        {@render askPart('packing', dumpDec.verdict !== 'proved', dumpDec.options)}
      </section>
    {/if}
    {#if longDec.count}
      <section class={['mi-dec', 'mi-dec-long', longDec.verdict]}>
        <div class="mi-dec-head"><b>Values over one byte</b><span class={['mi-verdict', longDec.verdict]}>{VERDICT_WORDS[longDec.verdict]}</span></div>
        <ul class="mi-dec-ev">
          {#if longDec.nibbled.count}<li class="ok">✓ {longDec.nibbled.count} split four bits a byte, high first: each of their lines reads 0000 aaaa.
            {#each longDec.nibbled.rows as r, k (k)}{k ? '; ' : ''}<button class="mi-said inline" onclick={() => showLine(r.page, r.line)}>{r.name}, {r.bytes} bytes</button>{/each}</li>{/if}
          {#if longDec.other.count}<li class="none">{longDec.other.count} split another way{longDec.other.pairs ? `, ${longDec.other.pairs} of them over two bytes` : ''}:
            {#each longDec.other.rows as r, k (k)}{k ? '; ' : ''}<button class="mi-said inline" onclick={() => showLine(r.page, r.line)}>{r.name}, {r.bytes} bytes</button>{/each}</li>{/if}
        </ul>
        {#if longDec.other.pairs}
          <select class="mi-dec-pick" bind:value={valueLong} aria-label="Values over two bytes">
            {#each longDec.options as o (o.key)}<option value={o.key}>{o.key ? `${o.label}, for the ${longDec.other.pairs} over two bytes` : o.label}</option>{/each}
          </select>
        {/if}
      </section>
    {/if}
  </div>
{/snippet}

{#snippet askPart(part, open, options)}
  {@const answer = answers[part]}
  {#if answer}
    <div class={['mi-ask-answer', answer.ok ? 'ok' : 'no']}>
      {#if answer.ok}
        Claude read: <b>{answer.label}</b>. {answer.reason}
        {@render lineLink(answer.page, answer.line, answer.quote)}
        <span class="mi-ask-note">A reading, not proof: the examples above and the synth in Capture judge it.</span>
      {:else}Not used: {answer.error}{/if}
    </div>
  {/if}
  {#if asking?.part === part}
    <div class="mi-ask">
      {#if !asking.request}
        <p>The manual has no passage about this to send.</p>
        <button class="mi-ask-open" onclick={() => { asking = null; }}>Close</button>
      {:else}
        <p>Claude ({asking.request.model}) is asked to pick one of the options above from these passages, and to quote the sentence that decides it. This text is sent to api.anthropic.com with your API key, and nothing else: not the rest of the manual, not the profile.</p>
        <details open><summary>What is sent ({asking.request.prompt.length} characters, {asking.request.passages.length} {asking.request.passages.length === 1 ? 'passage' : 'passages'})</summary>
          <pre class="mi-ask-text">{asking.request.system}

{asking.request.prompt}</pre></details>
        <label class="mi-ask-key">Your Anthropic API key<input type="password" autocomplete="off" bind:value={apiKey} placeholder="sk-ant-…" aria-label="Anthropic API key" /></label>
        <label class="mi-ask-keep"><input type="checkbox" bind:checked={keepKey} /> Keep the key on this computer</label>
        <div class="mi-ask-btns">
          <button class="asbtn primary mi-ask-send" onclick={sendAsk} disabled={sending || (!apiKey && !globalThis.__claudeClient)}>{sending ? 'Asking…' : 'Send'}</button>
          <button class="asbtn" onclick={() => { asking = null; }}>Cancel</button>
        </div>
      {/if}
    </div>
  {:else if open && options.length > 1}
    <button class="mi-ask-open" onclick={() => openAsk(part, options)}>Ask Claude to read it…</button>
  {/if}
{/snippet}

{#snippet idStatus(entry)}
  {#if entry.status === 'add'}<span class="mi-idst new">new</span>
  {:else if entry.status === 'same'}<span class="mi-idst">the profile's</span>
  {:else if entry.status === 'differs'}<span class="mi-idst warn" title="The profile's own value is kept">the profile has {entry.has}</span>{/if}
{/snippet}

<style>
  .mi-drop{display:flex;align-items:center;gap:14px;flex-wrap:wrap;border:1px dashed var(--line-2);border-radius:12px;padding:12px 16px;margin-bottom:16px;max-width:980px}
  .mi-drop.over{border-color:var(--accent);background:rgba(77,214,160,.06)}
  .mi-open{cursor:pointer;display:inline-block}
  .mi-hint{font-size:12px;color:var(--txt-faint)}
  .mi-file{margin-left:auto;font-size:12px;color:var(--txt-dim);font-family:'JetBrains Mono',monospace}
  .mi-bar{display:flex;gap:8px;align-items:center;margin-bottom:12px;flex-wrap:wrap}
  .mi-bar .tag{font-size:11.5px;color:var(--txt-dim);background:var(--bg);border:1px solid var(--line-2);border-radius:13px;padding:3px 10px}
  .mi-bar .tag b{color:var(--txt)}
  .mi-tagbtn{cursor:pointer;border-color:var(--amber-dim) !important}
  .mi-tagbtn.on,.mi-tagbtn:hover{border-color:var(--amber) !important;color:var(--amber) !important}

  .mi-review{display:grid;grid-template-columns:minmax(0,1.15fr) minmax(320px,1fr);gap:16px;height:calc(100vh - 300px);min-height:460px}
  .mi-pagecol,.mi-rowscol{display:flex;flex-direction:column;min-height:0;background:var(--panel);border:1px solid var(--line);border-radius:12px;overflow:hidden}
  .mi-pagebar{display:flex;align-items:center;gap:8px;padding:8px 10px;border-bottom:1px solid var(--line);background:var(--bg-2);font-size:12px;color:var(--txt-dim)}
  .mi-pagebar .spacer{flex:1}
  .mi-nav{background:var(--bg);border:1px solid var(--line-2);border-radius:6px;color:var(--txt-dim);min-width:26px;height:24px;cursor:pointer}
  .mi-nav.wide{padding:0 8px}
  .mi-nav:hover:not(:disabled){color:var(--accent);border-color:var(--accent-dim)}
  .mi-nav:disabled{opacity:.4;cursor:default}
  .mi-pageno{width:52px;background:var(--bg);border:1px solid var(--line-2);border-radius:5px;color:var(--txt);padding:2px 4px;font-size:12px}
  .mi-viewer{flex:1;overflow:auto;padding:0;background:#3a3f48}
  .mi-sheet{position:relative;display:inline-block;line-height:0;background:#fff;margin:0}
  .mi-sheet canvas{display:block}
  .mi-hl{position:absolute;border:1px solid rgba(77,214,160,.55);background:rgba(77,214,160,.12);border-radius:2px;padding:0;cursor:pointer}
  .mi-hl.doubt{border-color:rgba(224,162,60,.75);background:rgba(224,162,60,.14)}
  .mi-hl.out{border-style:dashed;border-color:rgba(120,120,120,.6);background:rgba(120,120,120,.08)}
  .mi-hl.sel{border:2px solid #0a84ff;background:rgba(10,132,255,.18);box-shadow:0 0 0 3px rgba(10,132,255,.25)}
  .mi-pagenote{padding:8px 12px;font-size:12px;color:var(--amber);background:var(--bg-2)}
  .mi-pagenote.dim{color:var(--txt-faint)}
  .mi-pic{display:block;height:auto}
  .mi-readbtns{display:flex;gap:8px;margin-top:8px;flex-wrap:wrap}
  .mi-readbtns .asbtn{margin:0}
  .mi-range{display:inline-flex;align-items:center;gap:6px;font-size:12px;color:var(--txt-dim)}
  .mi-stop{margin-left:10px;background:var(--bg);border:1px solid var(--line-2);border-radius:5px;color:var(--txt);font-size:11.5px;padding:2px 9px;cursor:pointer}
  .mi-stop:hover{border-color:var(--amber);color:var(--amber)}
  .mi-text{font-family:'JetBrains Mono',monospace;font-size:12px;line-height:1.55;color:#20242b;background:#fbfaf6;min-height:100%;padding:8px 0}
  .mi-tline{display:block;width:100%;text-align:left;white-space:pre;padding:0 12px 0 0;border:0;background:none;color:inherit;font:inherit}
  .mi-tline .ln{display:inline-block;width:44px;text-align:right;margin-right:12px;color:#9aa0a8;user-select:none}
  .mi-tline.hit{background:rgba(77,214,160,.14);cursor:pointer}
  .mi-tline.out{background:rgba(120,120,120,.1);text-decoration:line-through;text-decoration-color:rgba(0,0,0,.25)}
  .mi-tline.sel{background:rgba(10,132,255,.2);box-shadow:inset 3px 0 0 #0a84ff}
  .mi-tline.fmt{background:rgba(10,132,255,.2);box-shadow:inset 3px 0 0 #0a84ff}
  .mi-hl.fmt{pointer-events:none}
  .mi-view{margin-right:6px}
  .mi-view b{margin-left:3px;font-weight:600}
  .mi-fmt-ids{padding:10px 12px;border-bottom:1px solid var(--line);display:flex;flex-direction:column;gap:5px;font-size:12.5px}
  .mi-fmt-id{display:flex;align-items:baseline;gap:8px;flex-wrap:wrap}
  .mi-fmt-id>span:first-child{width:78px;color:var(--txt-faint);font-size:11.5px}
  .mi-fmt-id code,.mi-tokens{font-family:'JetBrains Mono',monospace;font-size:11.5px}
  .mi-fmt-id i{font-style:normal;color:var(--txt-faint);font-size:11.5px}
  .mi-idst{font-size:10.5px;color:var(--txt-faint);border:1px solid var(--line-2);border-radius:9px;padding:0 6px}
  .mi-idst.new{color:var(--accent);border-color:var(--accent-dim)}
  .mi-idst.warn{color:var(--amber);border-color:var(--amber-dim)}
  .mi-decisions{border-bottom:1px solid var(--line);display:flex;flex-direction:column}
  .mi-dec{padding:8px 12px;border-top:1px solid var(--line);font-size:12px;display:flex;flex-direction:column;gap:5px}
  .mi-dec-head{display:flex;align-items:baseline;gap:8px}
  .mi-verdict{font-size:10.5px;color:var(--txt-faint);border:1px solid var(--line-2);border-radius:9px;padding:0 6px}
  .mi-verdict.proved{color:var(--accent);border-color:var(--accent-dim)}
  .mi-verdict.contradicted,.mi-verdict.open{color:var(--amber);border-color:var(--amber-dim)}
  .mi-dump-ev{display:block;margin-left:12px;color:var(--txt-faint)}
  .mi-dump-ev.no{color:var(--amber)}
  .mi-dec-pick{align-self:flex-start;max-width:100%;background:var(--bg);color:var(--txt);border:1px solid var(--line-2);border-radius:5px;font-size:11.5px;padding:2px 4px}
  .mi-dec-said{color:var(--txt-faint);display:flex;flex-direction:column;gap:2px}
  .mi-said{background:none;border:0;padding:0;color:var(--txt-dim);text-align:left;cursor:pointer;font-size:11.5px;font-family:inherit}
  .mi-said:hover{color:var(--txt);text-decoration:underline}
  .mi-said.inline{display:inline}
  .mi-dec-ev{list-style:none;margin:0;padding:0;display:flex;flex-direction:column;gap:3px;color:var(--txt-dim)}
  .mi-dec-ev li.ok{color:var(--txt-dim)}
  .mi-dec-ev li.no{color:var(--amber)}
  .mi-dec-ev li.none{color:var(--txt-faint)}
  .mi-dec-ev .mi-said{display:block;margin-left:12px;color:var(--txt-faint)}
  .mi-dec-ev .mi-said.inline{display:inline;margin-left:0}
  .mi-ask{border:1px solid var(--line-2);border-radius:8px;padding:8px 10px;display:flex;flex-direction:column;gap:6px;background:var(--bg)}
  .mi-ask p{margin:0;color:var(--txt-faint)}
  .mi-ask-text{max-height:220px;overflow:auto;white-space:pre-wrap;font-size:11px;margin:4px 0 0;padding:6px;background:var(--bg-2, rgba(0,0,0,.2));border-radius:6px}
  .mi-ask-key{display:flex;flex-direction:column;gap:3px}
  .mi-ask-key input{font:inherit;padding:3px 6px}
  .mi-ask-keep{display:flex;align-items:center;gap:6px;color:var(--txt-faint)}
  .mi-ask-btns{display:flex;gap:8px}
  .mi-ask-open{align-self:flex-start;font-size:10.5px;padding:0 6px;background:var(--bg);color:var(--txt);border:1px solid var(--line-2);border-radius:4px;cursor:pointer}
  .mi-ask-answer{display:flex;flex-direction:column;gap:3px}
  .mi-ask-answer.no{color:var(--warn, #e0a040)}
  .mi-ask-note{color:var(--txt-faint)}
  .mi-dec-use{margin-left:6px;font-size:10.5px;padding:0 6px;background:var(--bg);color:var(--txt);border:1px solid var(--line-2);border-radius:4px;cursor:pointer}
  .mi-shape{padding:8px 12px;border-bottom:1px solid var(--line);cursor:pointer;font-size:12.5px}
  .mi-shape:hover{background:var(--panel-2)}
  .mi-shape.sel{background:rgba(10,132,255,.14);box-shadow:inset 3px 0 0 #0a84ff}
  .mi-shape.out{opacity:.55}
  .mi-shape-head{display:flex;align-items:center;gap:8px}
  .mi-shape-id{font-family:'JetBrains Mono',monospace;font-size:12px}
  .mi-kind{font-size:10.5px;color:var(--blue);border:1px solid var(--line-2);border-radius:9px;padding:0 6px}
  .mi-shape-name{color:var(--txt-dim);overflow:hidden;text-overflow:ellipsis;white-space:nowrap;flex:1;min-width:0}
  .mi-shape-head .mi-pg{margin-left:auto}
  .mi-have{color:var(--accent);width:13px;text-align:center}
  .mi-tokens{display:flex;flex-wrap:wrap;gap:4px;margin:6px 0 2px 21px}
  .mi-tokens span{padding:1px 4px;border-radius:3px;background:var(--bg)}
  .mi-tokens .var{color:var(--accent)}
  .mi-shape-note{margin:3px 0 0 21px;font-size:11.5px;color:var(--txt-faint)}
  .mi-shape-note.warn{color:var(--amber)}

  .mi-filters{display:flex;gap:8px;align-items:center;padding:8px 10px;border-bottom:1px solid var(--line);background:var(--bg-2)}
  .mi-seg{display:flex;border:1px solid var(--line-2);border-radius:6px;overflow:hidden}
  .mi-seg button{background:var(--bg);border:0;color:var(--txt-dim);font-size:12px;padding:4px 9px;cursor:pointer}
  .mi-seg button.on{background:var(--accent-dim);color:var(--accent)}
  .mi-filters select,.mi-search{background:var(--bg);border:1px solid var(--line-2);border-radius:6px;color:var(--txt);font-size:12px;padding:4px 6px}
  .mi-search{flex:1;min-width:80px}
  .mi-bulk{display:flex;gap:8px;align-items:center;padding:6px 10px;font-size:11.5px;color:var(--txt-faint);border-bottom:1px solid var(--line)}
  .mi-bulk span{flex:1}
  .mi-bulk button{background:none;border:1px solid var(--line-2);border-radius:5px;color:var(--txt-dim);font-size:11px;padding:2px 7px;cursor:pointer}
  .mi-bulk button:hover:not(:disabled){color:var(--accent);border-color:var(--accent-dim)}
  .mi-list{flex:1;overflow:auto;min-height:80px;outline:none}
  .mi-list:focus-visible{box-shadow:inset 0 0 0 2px var(--accent-dim)}
  .mi-row{display:flex;align-items:center;gap:8px;padding:5px 10px;border-bottom:1px solid var(--line);font-size:12.5px;cursor:pointer}
  .mi-row:hover{background:var(--panel-2)}
  .mi-row.sel{background:rgba(10,132,255,.14);box-shadow:inset 3px 0 0 #0a84ff}
  .mi-row.out .mi-name{color:var(--txt-faint);text-decoration:line-through}
  .mi-cc{font-family:'JetBrains Mono',monospace;font-size:10.5px;color:var(--blue);min-width:50px}
  .mi-cc.none{color:var(--txt-faint)}
  .mi-name{flex:1;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;color:var(--txt)}
  .mi-group{margin-left:8px;font-size:11px;color:var(--txt-faint)}
  .mi-sum{font-size:11px;color:var(--txt-dim);white-space:nowrap}
  .mi-doubt{color:#0a0a0a;background:var(--amber);border-radius:50%;width:15px;height:15px;font-size:10px;font-weight:800;display:inline-flex;align-items:center;justify-content:center}
  .mi-pg{font-size:10.5px;color:var(--txt-faint);font-family:'JetBrains Mono',monospace}
  .mi-empty{padding:16px;font-size:12px;color:var(--txt-faint)}

  .mi-edit{border-top:1px solid var(--line-2);padding:10px 12px;background:var(--bg-2);font-size:12px;max-height:46%;overflow:auto}
  .mi-from{color:var(--txt-faint);font-size:11px;margin-bottom:4px}
  .mi-raw{font-family:'JetBrains Mono',monospace;font-size:11px;color:var(--txt-dim);white-space:pre-wrap;word-break:break-word;margin-bottom:8px;padding:5px 7px;border-radius:5px;background:var(--bg)}
  .mi-grid{display:grid;grid-template-columns:2fr 1.4fr .8fr 1fr;gap:8px}
  .mi-edit label{display:flex;flex-direction:column;gap:3px;color:var(--txt-faint);font-size:11px}
  .mi-edit input:not([type=checkbox]),.mi-edit textarea{min-width:0;width:100%;box-sizing:border-box;background:var(--bg);border:1px solid var(--line-2);border-radius:5px;color:var(--txt);font-size:12px;padding:4px 6px;font-family:inherit}
  .mi-opts{margin-top:8px}
  .mi-opts textarea{font-family:'JetBrains Mono',monospace;resize:vertical}
  .mi-edit label.mi-use{flex-direction:row;align-items:center;gap:6px;margin-top:8px;color:var(--txt-dim)}
  .mi-notes{margin:8px 0 0;padding-left:18px;color:var(--amber)}

  .mi-finish{display:flex;align-items:flex-end;gap:12px;margin:16px 0 12px;flex-wrap:wrap}
  .mi-finish .asbtn{margin:0}
  .mi-label{display:flex;flex-direction:column;gap:3px;font-size:11px;color:var(--txt-faint)}
  .mi-label input{background:var(--bg);border:1px solid var(--line-2);border-radius:6px;color:var(--txt);font-size:13px;padding:7px 9px;min-width:240px}
  .mi-came{margin-top:6px}
</style>
