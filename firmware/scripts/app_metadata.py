"""Keep compiler paths and application metadata independent of the checkout."""
from pathlib import Path
import re
import struct

Import("env")

project = Path(env.subst("$PROJECT_DIR")).resolve()
version_header = project / "lib/FlipDoCore/src/TikDoVersion.hpp"
version = re.search(r'^#define TIKDO_VERSION "([^"]+)"$', version_header.read_text(), re.M)[1]
for path in {project, Path(env.subst("$PROJECT_PACKAGES_DIR")).resolve()}:
    env.Append(CCFLAGS=["-ffile-prefix-map=" + str(path) + "=."])


def stamp(target, source, env):
    # The Arduino SDK supplies a prebuilt esp_app_desc_t. Update only its
    # version and name in the linked ELF, before esptool hashes the ELF.
    path = Path(str(target[0]))
    elf = path.read_bytes()
    if elf[:6] != b"\x7fELF\x01\x01" or len(version.encode("ascii")) >= 32:
        raise ValueError("Expected ELF32 LE and a short ASCII version")
    pos = struct.unpack_from("<I", elf, 32)[0]
    size, count, table = struct.unpack_from("<HHH", elf, 46)
    sections = [struct.unpack_from("<10I", elf, pos + size * i) for i in range(count)]
    names = sections[table][4]
    offsets = [s[4] for s in sections if s[5] == 256 and
               elf.startswith(b".flash.appdesc\0", names + s[0])]
    if len(offsets) != 1 or elf[offsets[0]:offsets[0]+4] != bytes.fromhex("3254cdab"):
        raise ValueError("Unknown ESP application descriptor")
    with path.open("r+b") as fp:
        fp.seek(offsets[0] + 16)
        fp.write(struct.pack("<32s32s", version.encode("ascii"), b"TikDo"))


env.AddPostAction("$BUILD_DIR/${PROGNAME}.elf", stamp)
