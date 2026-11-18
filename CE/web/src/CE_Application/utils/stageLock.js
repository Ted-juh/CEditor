import commands from '../../../../shared/stageSafeCommands.json' with { type: 'json' };

export const STAGE_SAFE_COMMANDS = new Set(commands);

export function stageCommandAllowed(stageLocked, command) {
  return stageLocked !== true || STAGE_SAFE_COMMANDS.has(String(command ?? ''));
}
