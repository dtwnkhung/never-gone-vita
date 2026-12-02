# Third-party notices

The project license applies to this port's own contributions. The game and its
assets are not included or licensed by this project. The following components
have their own licenses:

- [so_util](https://github.com/Rinnegatamante/so_util): MIT, copyright Andy
  Nguyen. The loader cites so_util as a source; see
  [license](third_party_licenses/so_util-LICENSE).
- [kubridge](https://github.com/bythos14/kubridge): MIT, copyright Andy Nguyen;
  see [license](third_party_licenses/kubridge-LICENSE).
- [FalsoJNI](https://github.com/v-atamanenko/FalsoJNI): MIT, copyright
  Volodymyr Atamanenko; see [license](third_party_licenses/FalsoJNI-LICENSE).
  Local modifications are in [patches/FalsoJNI.patch](patches/FalsoJNI.patch).
- [vitaGL](https://github.com/Rinnegatamante/vitaGL): LGPL-3.0-or-later,
  copyright Rinnegatamante and contributors. See
  [LGPL](third_party_licenses/vitaGL-COPYING.LESSER) and
  [GPL](third_party_licenses/vitaGL-COPYING); local modifications are in
  [patches/vitaGL.patch](patches/vitaGL.patch).
- [stb_truetype](https://github.com/nothings/stb) and
  [dr_libs](https://github.com/mackron/dr_libs): licenses are included in the
  respective downloaded headers (MIT or public-domain alternatives).
- [Noto Sans](https://github.com/googlefonts/noto-fonts): SIL Open Font License;
  see [license](third_party_licenses/Noto-Fonts-LICENSE).

The VPK statically links modified vitaGL. Distributors must assess and satisfy
LGPL obligations for the binary, including providing the relevant notices,
source and an appropriate way to relink against a modified library. The VPK
alone does not provide the relinkable application objects.
