"""Writes third_party/notices/qt.txt from the parts list that comes with Qt.  python tools/qt_notice.py C:/Qt/6.12.1/msvc2022_64"""
import re, sys
from pathlib import Path

# Parts of the Qt files that the app ships: the name in Qt's list and what it is.
PARTS = {
    "qtbase": {
        "BundledPcre2": "PCRE2", "BundledPcre2_Attribution_pcre2-sljit": "PCRE2 stackless JIT", "BundledZLIB": "zlib", "BundledLibpng": "libpng",
        "BundledLibjpeg": "libjpeg-turbo", "BundledFreetype": "FreeType", "BundledFreetype_Attribution_freetype-bdf": "FreeType, BDF support",
        "BundledFreetype_Attribution_freetype-pcf": "FreeType, PCF support", "BundledHarfbuzz": "HarfBuzz",
        "Core_Attribution_unicode-character-database": "Unicode character database", "Core_Attribution_unicode-cldr": "Unicode CLDR",
        "Core_Attribution_blake2": "BLAKE2", "Core_Attribution_sha1": "SHA-1", "Core_Attribution_sha3_endian": "SHA-3, byte order",
        "Core_Attribution_rfc6234": "SHA-384 and SHA-512", "Core_Attribution_tinycbor": "TinyCBOR",
        "Core_Attribution_doubleconversion": "double-conversion", "Core_Attribution_easing": "Easing equations",
        "Core_Attribution_tika-mimetypes": "MIME types from Apache Tika", "Network_Attribution_psl-data": "Public suffix list",
        "Network_Attribution_libpsl": "Chromium, reading of the public suffix list", "Gui_Attribution_rhi-miniengine-d3d12-mipmap": "Mipmaps for Direct3D 12",
        "Gui_Attribution_grayraster": "FreeType, anti-aliasing", "Gui_Attribution_smooth-scaling-algorithm": "Smooth scaling",
        "Gui_Attribution_aglfn": "Adobe glyph list", "Gui_Attribution_xsvg": "Elliptic arcs", "Gui_Attribution_vulkanmemoryallocator": "Vulkan Memory Allocator",
        "Gui_Attribution_d3d12memoryallocator": "D3D12 Memory Allocator", "Gui_Attribution_emoji-segmenter": "Emoji segmenter",
        "Gui_Attribution_webgradients": "WebGradients", "Gui_Attribution_icc-srgb-color-profile": "sRGB color profile", "Gui_Attribution_md4c": "MD4C",
        "QWindowsIntegrationPlugin_Attribution_wintab": "WinTab headers"},
    "qtdeclarative": {"Qml_Attribution_masm": "JavaScript macro assembler", "QuickLayouts_Attribution_yoga": "Yoga"},
    "qtimageformats": {"QWebpPlugin_Attribution_libwebp": "libwebp"},
}
CONDITIONS = """Redistribution and use in source and binary forms, with or without modification, are permitted provided that the
following conditions are met:

* Redistributions of source code must retain the above copyright notice, this list of conditions and the following disclaimer.
* Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following
  disclaimer in the documentation and/or other materials provided with the distribution.
"""
NAMES = """* Neither the name of the copyright holder nor the names of its contributors may be used to endorse or promote products
  derived from this software without specific prior written permission.
"""
WARRANTY = """
THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING,
BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT
SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE
OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
"""
TEXTS = [
    ("BSD-3-Clause", CONDITIONS + NAMES + WARRANTY),
    ("BSD-2-Clause", CONDITIONS + WARRANTY),
    ("MIT", """Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files
(the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify,
merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE
LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR
IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
"""),
    ("Other licences", """The names above are the identifiers of https://spdx.org/licenses, where the full texts are. In particular:
FreeType: portions of this software are copyright The FreeType Project (https://freetype.org). All rights reserved.
libjpeg-turbo: this software is based in part on the work of the Independent JPEG Group.
Public suffix list: https://publicsuffix.org/list, Mozilla Public License 2.0.
"""),
]

def main(qt: Path):
    out = ["Parts contained in Qt 6.12.1 (https://www.qt.io)", "Made by tools/qt_notice.py from the parts lists that come with Qt.", ""]
    for module, parts in PARTS.items():
        text = next((qt / "sbom").glob(f"{module}-*[0-9].spdx")).read_text(encoding="utf-8", errors="strict")
        blocks = {b.split("\n", 1)[0].strip(): b for b in text.split("\nPackageName: ")[1:]}
        for name, shown in parts.items():
            b = blocks[name]
            licence = re.search(r"PackageLicenseConcluded: (.*)", b).group(1).replace("LicenseRef-", "")
            holder = re.search(r"PackageCopyrightText: <text>(.*?)</text>", b, re.S)
            out += [f"{shown}  ({licence})"] + [f"    {l.strip()}" for l in (holder.group(1) if holder else "").splitlines() if l.strip()] + [""]
    for name, text in TEXTS:
        out += ["-" * 70, name, "", text.strip(), ""]
    target = Path(__file__).resolve().parent.parent / "third_party/notices/qt.txt"
    target.write_text("\n".join(out), encoding="utf-8", newline="\n")
    print(f"{target}: {target.stat().st_size} bytes")

main(Path(sys.argv[1]))
