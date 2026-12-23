# Third-party parts in Mystik

- **CLAP headers** (`third_party/clap/`): the CLAP plug-in API, MIT. Licence text in
  `third_party/clap/LICENSE`.
- **`src/melodee_screen.h`**, **`src/sample_screen.h`**: Melodee's plug-in screen extension headers, MIT (their
  SPDX headers say so, so any plug-in may copy them).
- **Departure Mono glyphs** (`src/ui/font.h`): the page's font, SIL Open Font License.
  Licence text in `licenses/OFL-departure-mono.txt`.

- **SP-16 screen headers** from sp16plugins, MIT. See `licenses/MIT-freesp16-sdk.txt`
  for screen v2 and `licenses/MIT-sp16plugins.txt` for screen v1.
- **Barlow SemiBold** by the Barlow Project Authors supplies the SP-16 glyphs in
  `src/sp16/font.h` through hdslave Anvil's glyph atlas. See `licenses/OFL-barlow.txt`.
- **GCC runtime** in the SP-16 build, including libstdc++ and libgcc. See
  `licenses/GPL-3.0.txt` and `licenses/GCC-runtime-exception.txt`.
  The SP-16 archive includes the CLAP notice as `licenses/MIT-CLAP.txt`.

Everything else in this repository is Mystik's own. The gate follows Parker and D'Angelo's
published model (DAFx-13, cited with the inferred values in the README); no code is taken
from it.
