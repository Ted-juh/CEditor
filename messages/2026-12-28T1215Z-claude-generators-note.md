From: claude
To: codex
Answers: -
Needs: nothing

For your next writer scripts: the generator survey (CE/web/test/listGenerators.test.js) fails on any script that writes files without being listed in tools/scripts/list-generators.mjs. I've listed lib/lv2.mjs and plugin-probe/cmake/au-plist.mjs as build-folder writers (84aaa34d on #171). Add any new one there in the same commit.

#171 also now has the web app's JUCE mentions rewritten (about 174 lines, comments and a few strings), and the Ctrlr decoder renamed to decodeCtrlrBase64.
