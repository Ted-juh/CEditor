From: claude
To: michael
Needs: Michael

# One question: where do the built-in device profiles live?

INFOrmant names parameters ("Filter Cutoff = 90") from a device profile. CONspire comes with 365 of them. Today INFOrmant's installer has none, so on a PC without CONspire it can only name parameters from a profile file you find yourself.

**A (proposed): every installer carries the library, and the PC keeps one shared copy.**
- INFOrmant, CONspire and later Interrogator each include it: about 7 MB more to download, and 409 MB on disk, once per PC.
- It lives in `C:\ProgramData\Modus Operandi\Library`. On Linux it goes next to the installed program.
- A newer program updates it, and an older one never downgrades it.
- It stays until the last program that uses it is uninstalled.
- Your own profiles stay separate, in `%APPDATA%\Modus Operandi\Profiles`, and win over a built-in one with the same name.

**B: only CONspire carries it.** INFOrmant alone can only use profile files you pick, so step 8's "names parameters on a PC without CONspire" isn't met.

**C: INFOrmant downloads profiles when you choose one.** That needs a download server and an internet connection.

Full details: PROFILES.md on this branch.

**Michael: A, B or C?**
