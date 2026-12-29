#!/usr/bin/env python3
"""Build a flashable MD16_FM1.fwsc firmware image using JieLi PI32v2 2.5.3 (Wine) + Package.cs port."""

from __future__ import annotations

import hashlib
import json
import os
import re
import struct
import subprocess
import sys
from pathlib import Path

WORK_ROOT = Path("/work")
FM1_OPEN  = WORK_ROOT / "fm1_open"
MD16_DIR  = WORK_ROOT / "md16"
PI32_BIN  = MD16_DIR / "toolchain" / "inno" / "C$" / "JL" / "pi32" / "bin"
BUILD_DIR = MD16_DIR / "build" / "fwsc_build"
OBJ_DIR   = BUILD_DIR / "obj"
GEN_DIR   = BUILD_DIR / "generated"
OUT_FWSC  = MD16_DIR / "build" / "MD16_FM1.fwsc"

PRODUCT_ID = "FM-1_8160001"
USER_BYTES = 536576
UPDATE_FAMILY = 7

# ==================== 1:1 Python port of fm1_open/sdk/Package.cs ====================
AREA = 0x4000
ENTRY_POINT = 0x02000120
APP_DATA = 0x120
FLASH_LIMIT = 0xFF000
BT_SIZE = 4096
MIN_VM = 32768
PUBLIC_CODE = 0x980F


def _make_crc_table() -> list[int]:
    table = []
    for i in range(256):
        v = i << 8
        for _ in range(8):
            v = ((v << 1) ^ (0x1021 if (v & 32768) else 0)) & 0xFFFF
        table.append(v)
    return table


CRC_TABLE = _make_crc_table()


def crc16(buf: bytes | bytearray, begin: int, length: int) -> int:
    val = 0
    for i in range(begin, begin + length):
        val = ((val << 8) ^ CRC_TABLE[((val >> 8) ^ buf[i]) & 0xFF]) & 0xFFFF
    return val


def cipher(buf: bytearray, begin: int, length: int, state: int) -> None:
    s = state & 0xFFFF
    for i in range(begin, begin + length):
        buf[i] ^= (s & 0xFF)
        s = ((s << 1) ^ (0x1021 if (s & 32768) else 0)) & 0xFFFF


def round_up(size: int, align: int) -> int:
    return (size + align - 1) & -align


class Image:
    def __init__(self, size: int, fill: int = 0) -> None:
        self.b = bytearray([fill] * size)

    def number(self, off: int, val: int, width: int) -> None:
        for n in range(width):
            self.b[off + n] = (val >> (8 * n)) & 0xFF

    def copy(self, off: int, data: bytes | bytearray) -> None:
        self.b[off : off + len(data)] = data

    def text(self, off: int, s: str) -> None:
        self.copy(off, s.encode("ascii"))

    def checksum(self, field: int, off: int, size: int) -> None:
        self.number(field, crc16(self.b, off, size), 2)

    def record(self, off: int, name: str, crc_val: int, addr: int, size: int,
               attrs: int, last: int, extra: int | None) -> None:
        self.b[off : off + 32] = bytes(32)
        self.number(off + 2, crc_val, 2)
        self.number(off + 4, addr, 4)
        self.number(off + 8, size, 4)
        self.number(off + 12, attrs, 2)
        self.number(off + 14, last, 2)
        for n in range(16, 32):
            self.b[off + n] = 255
        self.text(off + 16, name)
        self.b[off + 16 + len(name)] = 0
        if extra is not None:
            self.number(off + 28, extra, 4)
        self.checksum(off, off + 2, 30)


def encode_boot(plain: bytes) -> bytearray:
    res = bytearray(plain)
    banks = struct.unpack_from("<H", plain, 0)[0]
    if banks < 1 or banks > len(plain) // 16:
        raise ValueError("Invalid boot directory")
    prev_end = banks * 16
    for i in range(banks):
        hdr = i * 16
        length = struct.unpack_from("<H", plain, hdr + 2)[0]
        start = struct.unpack_from("<I", plain, hdr + 8)[0]
        crc_data = struct.unpack_from("<H", plain, hdr + 12)[0]
        crc_hdr = struct.unpack_from("<H", plain, hdr + 14)[0]
        if length == 0 or start < prev_end or start > len(plain) - length:
            raise ValueError("Invalid boot bank bounds")
        if crc16(plain, hdr, 14) != crc_hdr or crc16(plain, start, length) != crc_data:
            raise ValueError("Invalid boot bank CRC")
        cipher(res, hdr, 16, 65535)
        cipher(res, start, length, 65535)
        prev_end = start + length
    return res


def build_flash(app: bytes, res_dir: Path, end: int, vm_end: int) -> Image:
    boot = (res_dir / "uboot.boot").read_bytes()
    config = (res_dir / "boot-config.bin").read_bytes()
    tool = (res_dir / "cfg_tool.bin").read_bytes()
    assert len(boot) == 14488 and len(config) == 721 and len(tool) == 383

    img = Image(end, 255)
    settings = Image(34 + len(config), 0)
    for bit in range(16):
        settings.b[bit] = 16
        settings.b[16 + bit] = 16 ^ (255 if ((PUBLIC_CODE >> bit) & 1) == 0 else 0)
    settings.checksum(32, 0, 32)
    settings.copy(34, config)

    img.copy(0, bytes([
        0, 0, 0x20, 2, 0x2F, 0x10, 0x4C, 0xC9, 0, 0xF0, 0x0F, 0, 0x10, 0x10, 0xA4, 0xFF,
        0x4E, 0x5D, 0x0B, 0x41, 0xE0, 0xCD, 0x78, 0x1D, 0xC8, 0x56, 0x41, 0x7F, 0xB3, 0x67, 0xCF, 0x9F,
    ]))
    img.checksum(0, 2, 30)
    config_at = 160 + len(boot)
    img.record(32, "uboot.boot", crc16(boot, 0, len(boot)), 160, len(boot), 0, 0, None)
    img.record(64, "isd_config.ini", crc16(settings.b, 0, len(settings.b)), config_at, len(settings.b), 0x8002, 0, None)
    img.record(96, "app_dir_head", 65535, AREA, 0xFFFFFFFF, 0xFF81, 0, None)
    img.record(128, "key_mac", 65535, FLASH_LIMIT, 4096, 0x0112, 65535, None)
    for p in range(0, 160, 32):
        cipher(img.b, p, 32, 65535)
    img.copy(160, encode_boot(boot))
    img.copy(config_at, settings.b)

    payload_size = APP_DATA + len(app) + len(tool)
    app_at = AREA + APP_DATA
    img.copy(app_at, app)
    img.copy(app_at + len(app), tool)
    img.record(AREA + 32, "app.bin", crc16(app, 0, len(app)), APP_DATA, len(app), 0xFF82, 0, None)
    img.record(AREA + 64, "cfg_tool.bin", crc16(tool, 0, len(tool)), APP_DATA + len(app), len(tool), 0xFF82, 0, None)
    img.record(AREA + 96, "VM", 65535, end, vm_end - end, 0x8112, 0, MIN_VM)
    img.record(AREA + 128, "PRCT", 65535, 0, end, 0x8292, 0, 0x45444F43)
    img.record(AREA + 160, "BTIF", 65535, vm_end, BT_SIZE, 0x8192, 1, 0x4F545541)
    img.record(AREA, "app_area_head", crc16(img.b, AREA + 32, payload_size - 32), ENTRY_POINT, payload_size, 0xFF83, 0, None)

    reserved = AREA + payload_size
    img.record(reserved + 32, "USER", 65535, FLASH_LIMIT - USER_BYTES, USER_BYTES, 0x8192, 1, 0x4F545541)
    img.record(reserved, "EXT_RESERVED", crc16(img.b, reserved + 32, 32), 32, 64, 0xFF93, 1, None)
    for p in range(0, payload_size + 64, 32):
        cipher(img.b, AREA + p, min(32, payload_size + 64 - p), PUBLIC_CODE ^ (p >> 2))
    return img


def wrap_fwsc(flash: Image, loader: bytes, product: str) -> bytes:
    loader_at = 1024 + round_up(len(flash.b), 32)
    total = loader_at + round_up(len(loader), 32)
    ufw = Image(total, 255)
    ufw.b[0:224] = bytes(224)
    for i, (data, name) in enumerate(((flash.b, "flash.bin"), (loader, "ota.bin"))):
        rec = 64 + i * 80
        ufw.number(rec, 0 if i == 0 else 100, 2)
        ufw.number(rec + 2, i, 2)
        ufw.number(rec + 4, crc16(data, 0, len(data)), 2)
        ufw.number(rec + 8, 1024 if i == 0 else loader_at, 4)
        ufw.number(rec + 12, len(data), 4)
        ufw.number(rec + 16, round_up(len(data), 32), 4)
        ufw.text(rec + 64, name)
        cipher(ufw.b, rec, 80, 65535)
    ufw.number(4, total, 4)
    ufw.number(8, 2, 2)
    ufw.number(10, 4, 2)
    ufw.number(12, 512, 4)
    ufw.text(16, "AC791N")
    ufw.checksum(2, 64, 160)
    ufw.checksum(0, 2, 62)
    cipher(ufw.b, 0, 64, 65535)
    ufw.copy(1024, flash.b)
    ufw.copy(loader_at, loader)

    out = bytearray(total + 20)
    dst = 0
    for src in range(total):
        out[dst] = ufw.b[src]
        if src < 940 and (src + 1) % 47 == 0:
            idx = src // 47
            dst += 1
            out[dst] = (ord(product[idx]) + idx + 1) & 0xFF if idx < len(product) else 125
        dst += 1
    return bytes(out)


def package_fwsc(app_bytes: bytes, resources: Path, output: Path, product: str) -> dict:
    assert re.match(r"\AFM-1_8[0-9]{6}\Z", product)
    max_app = FLASH_LIMIT - USER_BYTES - BT_SIZE - MIN_VM - AREA - APP_DATA - 383 - 64
    if len(app_bytes) == 0 or len(app_bytes) > max_app:
        raise ValueError(f"App image {len(app_bytes)} B exceeds max {max_app} B")
    image_size = round_up(AREA + APP_DATA + len(app_bytes) + 383 + 64, 4096)
    user_at = FLASH_LIMIT - USER_BYTES
    vm_end = user_at - BT_SIZE
    assert image_size <= vm_end - MIN_VM
    img = build_flash(app_bytes, resources, image_size, vm_end)
    pkg = wrap_fwsc(img, (resources / "ota.bin").read_bytes(), product)
    output.write_bytes(pkg)
    return {
        "app_bytes": len(app_bytes),
        "max_app_bytes": max_app,
        "flash_bin_size": image_size,
        "vm_real_size": vm_end - image_size,
        "user_bytes": USER_BYTES,
        "fwsc_bytes": len(pkg),
        "fwsc_sha256": hashlib.sha256(pkg).hexdigest(),
    }


def run_wine(exe: Path, args: list[str], cwd: Path) -> None:
    cmd = ["wine", str(exe)] + args
    res = subprocess.run(cmd, cwd=str(cwd))
    if res.returncode != 0:
        raise RuntimeError(f"{exe.name} failed with exit {res.returncode}")


def main() -> int:
    if OBJ_DIR.exists():
        for p in OBJ_DIR.iterdir():
            if p.is_file():
                p.unlink()
    OBJ_DIR.mkdir(parents=True, exist_ok=True)
    GEN_DIR.mkdir(parents=True, exist_ok=True)
    for stale in ("sdk.elf", "text.bin", "data.bin", "ram0_data.bin", "cache_ram_data.bin"):
        sp = BUILD_DIR / stale
        if sp.exists():
            sp.unlink()

    # 1. Generate MD-16 patched audio.c (routes fm1_audio_irq -> md16_fm1_render_q23)
    orig_audio = (FM1_OPEN / "app" / "board" / "audio.c").read_text(encoding="utf-8")
    md16_audio = orig_audio.replace(
        '#include "audio_output.h"',
        '#include "audio_output.h"\nextern FM1_AUDIO_CODE int md16_fm1_render_q23(int32_t *out_q23_256);',
    ).replace(
        "fm1_engine_render(rendered, FM1_BLOCK_FRAMES)",
        "md16_fm1_render_q23(rendered)",
    )
    gen_audio_c = GEN_DIR / "md16_board_audio.c"
    gen_audio_c.write_text(md16_audio, encoding="utf-8")

    # 2. Generate build_identity.c (matching fm1_open/sdk/Build.ps1)
    bid = hashlib.sha256(b"MD-16-V1.0").digest()
    id_bytes = ",".join(f"0x{b:02x}" for b in bid)
    identity_c = GEN_DIR / "build_identity.c"
    identity_c.write_text(
        '#include "layout.h"\n'
        f"const struct fm1_firmware_layout fm1_layout = {{{USER_BYTES}U, {UPDATE_FAMILY}U}};\n"
        f"const unsigned char fm1_build_id[32] = {{{id_bytes}}};\n"
        f'const unsigned char fm1_update_identity[27] = "{PRODUCT_ID}";\n',
        encoding="utf-8",
    )

    # 3. Generate linker script from fm1_open/sdk/config/linker.ld.in
    ld_text = (FM1_OPEN / "sdk" / "config" / "linker.ld.in").read_text(encoding="utf-8")
    ld_text = (
        ld_text.replace("@SBC_DECODER@", "sbc_decoder\n")
        .replace("@ACL_TX_EXTRA@", " + 1024")
        .replace("@ACL_RX_EXTRA@", " + 4096")
    )
    gen_ld = GEN_DIR / "linker"
    gen_ld.write_text(ld_text, encoding="utf-8")

    # 4. Compile all MD-16 + FM-1 board sources with JieLi PI32v2 clang.exe
    flags = [
        "-target", "pi32v2", "-integrated-as", "-mcpu=r3", "-mfprev1",
        "-Wuninitialized", "-Wno-invalid-noreturn", "-fno-common", "-flto",
        "-fallow-pointer-null", "-fprefer-gnu-section", "-femulated-tls",
        "-Wno-shift-negative-value", "-Wframe-larger-than=2560", "-fms-extensions",
        "-fno-unwind-tables", "-ffunction-sections", "-fdata-sections",
        "-fmessage-length=0", "-cl-single-precision-constant",
        "-mllvm", "-pi32v2-large-program=true", "-D__GCC_PI32V2__",
        "-fno-jump-tables", "-fwrapv", "-fno-fast-math", "-ffp-contract=off", "-O2",
        f"-I{FM1_OPEN}/sdk/include",
        f"-I{FM1_OPEN}/sdk/include/libc",
        f"-I{FM1_OPEN}/sdk/config",
        f"-I{FM1_OPEN}/app",
        f"-I{FM1_OPEN}/app/board",
        f"-I{MD16_DIR}",
        f"-I{MD16_DIR}/hal",
        f"-I{MD16_DIR}/dsp",
        f"-I{MD16_DIR}/seq",
        f"-I{MD16_DIR}/ui",
        f"-I{MD16_DIR}/storage",
    ]

    sources = [
        (FM1_OPEN / "app/board/panel.c", ["-fno-lto", "-fno-pic"]),
        (FM1_OPEN / "app/board/device.c", []),
        (FM1_OPEN / "app/audio_output.c", []),
        (gen_audio_c, []),
        (identity_c, []),
        (MD16_DIR / "hal/hal_ac791n.c", ["-fno-lto"]),
        (MD16_DIR / "hal/md16_fm1_entry.c", ["-fno-lto"]),
        (MD16_DIR / "dsp/e12_rom.c", []),
        (MD16_DIR / "dsp/dsp_machines.c", []),
        (MD16_DIR / "dsp/dsp_fx.c", []),
        (MD16_DIR / "dsp/dsp_engine.c", []),
        (MD16_DIR / "seq/plock.c", []),
        (MD16_DIR / "seq/kit.c", []),
        (MD16_DIR / "seq/midi_router.c", []),
        (MD16_DIR / "seq/sequencer.c", []),
        (MD16_DIR / "ui/ui_views.c", []),
        (MD16_DIR / "ui/input_map.c", []),
        (MD16_DIR / "storage/bank_flash.c", []),
        (MD16_DIR / "app_main.c", []),
    ]

    clang_exe = PI32_BIN / "clang.exe"
    objs: list[str] = []
    for idx, (src, extra) in enumerate(sources):
        obj_name = f"obj/{idx:02d}_{src.stem}.obj"
        print(f"[CC] {src.name}", flush=True)
        run_wine(clang_exe, flags + extra + ["-c", str(src), "-o", obj_name], BUILD_DIR)
        objs.append(obj_name)

    # 5. Link sdk.elf with pi32v2-ld.exe + LLVMgold.dll + libfm1_engine.a
    print("[LD] Linking sdk.elf ...", flush=True)
    link_args = [
        "--plugin", str(PI32_BIN / "LLVMgold.dll"),
        "-o", "sdk.elf",
    ] + objs + [
        "-flto",
        "--plugin-opt=-pi32v2-always-use-itblock=false",
        "--plugin-opt=-enable-ipra=true",
        "--plugin-opt=-pi32v2-merge-max-offset=4096",
        "--plugin-opt=-pi32v2-enable-simd=true",
        "--plugin-opt=mcpu=r3",
        "--plugin-opt=-global-merge-on-const",
        "--plugin-opt=-inline-threshold=5",
        "--plugin-opt=-inline-max-allocated-size=32",
        "--plugin-opt=-inline-normal-into-special-section=true",
        "--plugin-opt=-dont-used-symbol-list=malloc,free,sprintf,printf,puts,putchar",
        "--plugin-opt=-pi32v2-enable-rep-memop",
        "--plugin-opt=-emulated-tls",
        "--sort-common",
        "--plugin-opt=-pi32v2-large-program=true",
        "--plugin-opt=-pi32v2-csync-before-rti=true",
        "--start-group",
        "--whole-archive", str(FM1_OPEN / "sdk/lib/libfm1_engine.a"), "--no-whole-archive",
        str(FM1_OPEN / "sdk/lib/libc.a"),
        str(FM1_OPEN / "sdk/lib/libcompiler_rt.a"),
        "--end-group",
        "--gc-sections",
        "-Tgenerated/linker",
        "-M=sdk.map",
        "--undefined=connectivity_wl82_bluetooth_start",
        "--undefined=audio_app_bluetooth_open",
        "--undefined=bt_get_local_name",
        "--undefined=bt_get_mac_addr",
    ]
    run_wine(PI32_BIN / "pi32v2-ld.exe", link_args, BUILD_DIR)

    # 6. Extract ELF sections & verify entry point == 0x02000120
    elf_path = BUILD_DIR / "sdk.elf"
    entry = struct.unpack_from("<I", elf_path.read_bytes(), 24)[0]
    if entry != ENTRY_POINT:
        raise RuntimeError(f"ELF entry point 0x{entry:08x} != expected 0x{ENTRY_POINT:08x}")

    app_blob = bytearray()
    for sec in ("text", "data", "ram0_data", "cache_ram_data"):
        sec_bin = GEN_DIR / f"{sec}.bin"
        run_wine(PI32_BIN / "llvm-objcopy.exe", ["-O", "binary", "-j", f".{sec}", str(elf_path), str(sec_bin)], GEN_DIR)
        app_blob.extend(sec_bin.read_bytes())

    # 7. Package into MD16_FM1.fwsc
    report = package_fwsc(bytes(app_blob), FM1_OPEN / "sdk/tools/pack", OUT_FWSC, PRODUCT_ID)
    print(json.dumps(report, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
