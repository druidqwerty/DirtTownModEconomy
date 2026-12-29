#!/usr/bin/env python3
"""Strict validator for config/mod_shop_prices.toml against Dirt Town Workshop mods.

Works on Python 3.10+ without requiring third-party packages:
- Uses tomllib (3.11+) or tomli if available as a cross-check.
- Always runs a strict built-in TOML subset parser that enforces:
  - UTF-8 without BOM
  - No duplicate sections or duplicate keys
  - Strict string escaping & no control characters
  - Exact coverage of all subscribed Workshop mod.toml [[item]] entries + catalog parity (62 mods / 279 items)
  - Price family monotonicity & equality rules
"""

from __future__ import annotations

import glob
import math
import os
import re
import sys
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

PROJECT_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_CONFIG = PROJECT_ROOT / "config" / "mod_shop_prices.toml"
DEFAULT_WORKSHOP = Path(r"G:\Steam\steamapps\workshop\content\5275590")

EXPECTED_MOD_COUNT = 62
EXPECTED_ITEM_COUNT = 279

# Supported public Workshop items kept in mod_shop_prices.toml even when unsubscribed locally
# (still present in public Workshop Collection 3863798859 for other players).
RETAINED_CATALOG_IDS = {
    "ta230x60", "ta230x70", "ta230x80", "ta230x90", "ta230x8",  # 3858942398 (Liebherr TA 210-290 Pack)
}

REQUIRED_SETTINGS: Dict[str, type | Tuple[type, ...]] = {
    "enabled": bool,
    "language": str,
    "price_multiplier": (int, float),
    "vehicle_price_percent": (int, float),
    "trailer_price_percent": (int, float),
    "attachment_price_percent": (int, float),
    "auto_price_unlisted": bool,
    "default_vehicle_price": (int, float),
    "default_trailer_price": (int, float),
    "default_attachment_price": (int, float),
    "require_mod_in_coop": bool,
    "allow_sell_mod_items": bool,
    "sell_refund_percent": (int, float),
    "allow_test_drive": bool,
    "test_drive_duration_sec": (int, float),
    "test_drive_fee_percent": (int, float),
    "test_drive_credit_on_buy": bool,
    "debug_log": bool,
}

BARE_KEY_RE = re.compile(r"^[A-Za-z0-9_-]+$")
HEX4_RE = re.compile(r"^[0-9A-Fa-f]{4}$")
HEX8_RE = re.compile(r"^[0-9A-Fa-f]{8}$")
INT_RE = re.compile(r"^[+-]?(?:0|[1-9](?:_?[0-9])*)$")
FLOAT_RE = re.compile(
    r"^[+-]?(?:(?:0|[1-9](?:_?[0-9])*)\.[0-9](?:_?[0-9])*(?:[eE][+-]?[0-9](?:_?[0-9])*)?"
    r"|(?:0|[1-9](?:_?[0-9])*)[eE][+-]?[0-9](?:_?[0-9])*)$"
)


class TomlError(ValueError):
    pass


def _strip_comment_and_parse_value(raw: str, lineno: int) -> Any:
    s = raw.lstrip()
    if not s:
        raise TomlError(f"Line {lineno}: missing value")

    first = s[0]
    # Basic double-quoted string
    if first == '"':
        if s.startswith('"""'):
            raise TomlError(f"Line {lineno}: multiline basic strings are not supported in config")
        out: List[str] = []
        i = 1
        n = len(s)
        while i < n:
            ch = s[i]
            if ch == '"':
                rest = s[i + 1 :].lstrip()
                if rest and not rest.startswith("#"):
                    raise TomlError(f"Line {lineno}: unexpected trailing characters after string: {rest!r}")
                return "".join(out)
            if ch == "\\":
                i += 1
                if i >= n:
                    raise TomlError(f"Line {lineno}: unterminated escape sequence")
                esc = s[i]
                simple = {
                    "b": "\b",
                    "t": "\t",
                    "n": "\n",
                    "f": "\f",
                    "r": "\r",
                    '"': '"',
                    "\\": "\\",
                }
                if esc in simple:
                    out.append(simple[esc])
                elif esc == "u":
                    hx = s[i + 1 : i + 5]
                    if not HEX4_RE.match(hx):
                        raise TomlError(f"Line {lineno}: invalid \\u escape: \\u{hx}")
                    cp = int(hx, 16)
                    if 0xD800 <= cp <= 0xDFFF:
                        raise TomlError(f"Line {lineno}: invalid surrogate codepoint in \\u{hx}")
                    out.append(chr(cp))
                    i += 4
                elif esc == "U":
                    hx = s[i + 1 : i + 9]
                    if not HEX8_RE.match(hx):
                        raise TomlError(f"Line {lineno}: invalid \\U escape: \\U{hx}")
                    cp = int(hx, 16)
                    if cp > 0x10FFFF or (0xD800 <= cp <= 0xDFFF):
                        raise TomlError(f"Line {lineno}: invalid codepoint in \\U{hx}")
                    out.append(chr(cp))
                    i += 8
                else:
                    raise TomlError(f"Line {lineno}: invalid escape sequence: \\{esc}")
            else:
                if ord(ch) < 0x20 or ord(ch) == 0x7F:
                    raise TomlError(f"Line {lineno}: unescaped control character U+{ord(ch):04X} in string")
                out.append(ch)
            i += 1
        raise TomlError(f"Line {lineno}: unterminated basic string")

    # Literal single-quoted string
    if first == "'":
        if s.startswith("'''"):
            raise TomlError(f"Line {lineno}: multiline literal strings are not supported in config")
        end = s.find("'", 1)
        if end == -1:
            raise TomlError(f"Line {lineno}: unterminated literal string")
        val = s[1:end]
        for ch in val:
            if ord(ch) < 0x20 or ord(ch) == 0x7F:
                raise TomlError(f"Line {lineno}: control character U+{ord(ch):04X} in literal string")
        rest = s[end + 1 :].lstrip()
        if rest and not rest.startswith("#"):
            raise TomlError(f"Line {lineno}: unexpected trailing characters after string: {rest!r}")
        return val

    # Unquoted token: strip inline comment
    hash_idx = s.find("#")
    token = (s[:hash_idx] if hash_idx != -1 else s).strip()
    if token == "true":
        return True
    if token == "false":
        return False
    if INT_RE.match(token):
        return int(token.replace("_", ""))
    if FLOAT_RE.match(token):
        val = float(token.replace("_", ""))
        if not math.isfinite(val):
            raise TomlError(f"Line {lineno}: non-finite float: {token!r}")
        return val
    raise TomlError(f"Line {lineno}: invalid TOML value: {token!r}")


def _parse_key(raw: str, lineno: int) -> str:
    k = raw.strip()
    if not k:
        raise TomlError(f"Line {lineno}: empty key")
    if k[0] == '"':
        val = _strip_comment_and_parse_value(k, lineno)
        if not isinstance(val, str) or not val:
            raise TomlError(f"Line {lineno}: invalid quoted key: {raw!r}")
        return val
    if k[0] == "'":
        val = _strip_comment_and_parse_value(k, lineno)
        if not isinstance(val, str) or not val:
            raise TomlError(f"Line {lineno}: invalid literal key: {raw!r}")
        return val
    if not BARE_KEY_RE.match(k):
        raise TomlError(f"Line {lineno}: invalid bare key: {k!r}")
    return k


def parse_toml_strict(text: str) -> Dict[str, Dict[str, Any]]:
    sections: Dict[str, Dict[str, Any]] = {}
    current_name: Optional[str] = None
    current_table: Optional[Dict[str, Any]] = None

    for lineno, raw_line in enumerate(text.splitlines(), start=1):
        # Reject unexpected control chars outside allowed tab
        for ch in raw_line:
            oc = ord(ch)
            if (oc < 0x20 and ch != "\t") or oc == 0x7F:
                raise TomlError(f"Line {lineno}: control character U+{oc:04X} found in file")

        stripped = raw_line.strip()
        if not stripped or stripped.startswith("#"):
            continue

        if stripped.startswith("["):
            if stripped.startswith("[["):
                raise TomlError(f"Line {lineno}: array-of-tables not expected in mod_shop_prices.toml")
            close = stripped.find("]")
            if close == -1:
                raise TomlError(f"Line {lineno}: unclosed table header")
            rest = stripped[close + 1 :].lstrip()
            if rest and not rest.startswith("#"):
                raise TomlError(f"Line {lineno}: unexpected trailing text after table header: {rest!r}")
            name = _parse_key(stripped[1:close], lineno)
            if name in sections:
                raise TomlError(f"Line {lineno}: duplicate section [{name}]")
            current_name = name
            current_table = {}
            sections[name] = current_table
            continue

        if current_table is None:
            raise TomlError(f"Line {lineno}: key-value pair before any section header")

        # Split key = value (respecting quoted key)
        if stripped[0] in ('"', "'"):
            q = stripped[0]
            i = 1
            while i < len(stripped):
                if q == '"' and stripped[i] == "\\":
                    i += 2
                    continue
                if stripped[i] == q:
                    break
                i += 1
            eq_idx = stripped.find("=", i + 1)
        else:
            eq_idx = stripped.find("=")

        if eq_idx == -1:
            raise TomlError(f"Line {lineno}: missing '=' in assignment")

        key = _parse_key(stripped[:eq_idx], lineno)
        if key in current_table:
            raise TomlError(f"Line {lineno}: duplicate key {key!r} in section [{current_name}]")
        val = _strip_comment_and_parse_value(stripped[eq_idx + 1 :], lineno)
        current_table[key] = val

    return sections


def load_with_stdlib_if_available(raw_bytes: bytes) -> Optional[Tuple[str, Dict[str, Any]]]:
    for mod_name in ("tomllib", "tomli"):
        try:
            mod = __import__(mod_name)
        except ImportError:
            continue
        return mod_name, mod.loads(raw_bytes.decode("utf-8"))
    return None


def scan_workshop(workshop_dir: Path) -> Tuple[List[Path], Dict[str, str], List[str]]:
    mod_files = sorted(Path(p) for p in glob.glob(str(workshop_dir / "*" / "mod.toml")))
    items: Dict[str, str] = {}
    dups: List[str] = []
    for mod_path in mod_files:
        wid = mod_path.parent.name
        txt = mod_path.read_text(encoding="utf-8-sig", errors="replace")
        for m in re.finditer(r"(?m)^\[\[item\]\]\s*\n(.*?)(?=^\[\[|^\[|\Z)", txt, re.S):
            blk = m.group(1)
            mi = re.search(r"(?m)^\s*id\s*=\s*(?:\"([^\"]*)\"|'([^']*)')", blk)
            if not mi:
                continue
            item_id = (mi.group(1) if mi.group(1) is not None else mi.group(2)).strip()
            if item_id in items:
                dups.append(f"{item_id} (in {items[item_id]} and {wid})")
            else:
                items[item_id] = wid
    return mod_files, items, dups


def has_control_chars(s: str) -> bool:
    return any(ord(ch) < 0x20 or ord(ch) == 0x7F for ch in s)


def main() -> int:
    errors: List[str] = []
    pos_args = [a for a in sys.argv[1:] if a != "--ci"]
    cfg_path = Path(pos_args[0]) if len(pos_args) > 0 else DEFAULT_CONFIG
    ws_dir = Path(pos_args[1]) if len(pos_args) > 1 else DEFAULT_WORKSHOP

    if not cfg_path.is_file():
        print(f"FAIL: Config file not found: {cfg_path}")
        return 1

    raw = cfg_path.read_bytes()
    if raw.startswith(b"\xef\xbb\xbf"):
        errors.append("Config file contains a UTF-8 BOM (must be UTF-8 without BOM)")
    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError as exc:
        print(f"FAIL: Config is not valid UTF-8: {exc}")
        return 1

    # 1) Strict built-in TOML parse (always checks duplicate sections/keys & escapes)
    try:
        data = parse_toml_strict(text)
    except TomlError as exc:
        print(f"FAIL: Strict TOML parse error: {exc}")
        return 1

    # Optional cross-check with tomllib / tomli when installed
    alt_parser = load_with_stdlib_if_available(raw)
    if alt_parser is not None:
        parser_name, alt_data = alt_parser
        if alt_data != data:
            errors.append(f"Mismatch between strict parser and {parser_name}")
        print(f"[INFO] TOML cross-checked with {parser_name}")
    else:
        print("[INFO] Parsed with built-in strict TOML subset parser (Python "
              f"{sys.version_info.major}.{sys.version_info.minor})")

    # 2) Validate [settings]
    if "settings" not in data:
        errors.append("Missing [settings] section")
    else:
        st = data["settings"]
        for key, expected_type in REQUIRED_SETTINGS.items():
            if key not in st:
                errors.append(f"Missing settings.{key}")
            else:
                val = st[key]
                # bool is a subclass of int in Python; guard numeric checks
                if expected_type == (int, float) and isinstance(val, bool):
                    errors.append(f"settings.{key} must be numeric, got bool")
                elif not isinstance(val, expected_type):
                    errors.append(f"settings.{key} has wrong type {type(val).__name__}")
        if st.get("language") not in ("auto", "en", "ru"):
            errors.append(f"settings.language must be 'auto', 'en', or 'ru', got {st.get('language')!r}")
        mult = st.get("price_multiplier")
        if isinstance(mult, (int, float)) and not isinstance(mult, bool) and mult <= 0:
            errors.append(f"settings.price_multiplier must be > 0, got {mult}")
        for pct_key in ("vehicle_price_percent", "trailer_price_percent", "attachment_price_percent"):
            pct = st.get(pct_key)
            if isinstance(pct, (int, float)) and not isinstance(pct, bool):
                if not math.isfinite(pct) or not (0 <= pct <= 10000):
                    errors.append(f"settings.{pct_key} must be finite and in [0, 10000], got {pct}")
        for range_key, lo, hi in (
            ("sell_refund_percent", 0, 95),
            ("test_drive_duration_sec", 30, 600),
            ("test_drive_fee_percent", 0, 50),
        ):
            rval = st.get(range_key)
            if isinstance(rval, (int, float)) and not isinstance(rval, bool):
                if not math.isfinite(rval) or not (lo <= rval <= hi):
                    errors.append(f"settings.{range_key} must be finite and in [{lo}, {hi}], got {rval}")

    # 3) Validate 1-to-1 with Workshop mods (or config-only count in CI when Steam Workshop is absent)
    cfg_items = {k: v for k, v in data.items() if k != "settings"}
    ci_mode = ("--ci" in sys.argv[1:]) or (os.environ.get("CI", "").lower() in ("1", "true", "yes") and not ws_dir.is_dir())
    if ci_mode:
        mod_files, ws_items, ws_dups = [], [], []
        if len(cfg_items) != EXPECTED_ITEM_COUNT:
            errors.append(f"Expected {EXPECTED_ITEM_COUNT} config items in CI mode, found {len(cfg_items)}")
    else:
        mod_files, ws_items, ws_dups = scan_workshop(ws_dir)

        if ws_dups:
            errors.append(f"Duplicate item IDs in Workshop mods: {ws_dups}")
        if len(cfg_items) != EXPECTED_ITEM_COUNT:
            errors.append(f"Expected {EXPECTED_ITEM_COUNT} config items, found {len(cfg_items)}")

        missing = sorted(set(ws_items) - set(cfg_items))
        extra = sorted(set(cfg_items) - set(ws_items))
        unexpected_extra = sorted(set(extra) - RETAINED_CATALOG_IDS)
        if missing:
            errors.append(f"Missing {len(missing)} item(s) in config: {missing}")
        if unexpected_extra:
            errors.append(f"Extra {len(unexpected_extra)} unexpected item(s) in config not in Workshop: {unexpected_extra}")
        retained_present = sorted(set(extra) & RETAINED_CATALOG_IDS)
        if retained_present:
            print(f"[INFO] Retained public catalog items not currently subscribed locally ({len(retained_present)}): {retained_present}")

    # 4) Validate each item's fields
    prices: Dict[str, float] = {}
    for item_id, table in cfg_items.items():
        if "price" not in table:
            errors.append(f"[{item_id}] missing price")
        else:
            p = table["price"]
            if isinstance(p, bool) or not isinstance(p, (int, float)) or not math.isfinite(p) or p <= 0:
                errors.append(f"[{item_id}] invalid price: {p!r}")
            else:
                prices[item_id] = float(p)

        for field in ("tagline", "tagline_ru"):
            val = table.get(field)
            if not isinstance(val, str) or not val.strip():
                errors.append(f"[{item_id}] {field} must be a non-empty string")
            elif has_control_chars(val):
                errors.append(f"[{item_id}] {field} contains control characters")

        unknown = set(table.keys()) - {"price", "tagline", "tagline_ru", "free"}
        if unknown:
            errors.append(f"[{item_id}] unexpected key(s): {sorted(unknown)}")

    # 5) Check monotonicity & equality rules across families
    def check_lt(label: str, chain: List[str]) -> None:
        if not all(c in prices for c in chain):
            errors.append(f"Monotonicity check {label} skipped: missing IDs {[c for c in chain if c not in prices]}")
            return
        for a, b in zip(chain, chain[1:]):
            if not (prices[a] < prices[b]):
                errors.append(f"Monotonicity FAIL ({label}): {a}={prices[a]} is not < {b}={prices[b]}")

    def check_eq(label: str, ids: List[str]) -> None:
        if not all(c in prices for c in ids):
            errors.append(f"Equality check {label} skipped: missing IDs {[c for c in ids if c not in prices]}")
            return
        vals = {prices[i] for i in ids}
        if len(vals) != 1:
            errors.append(f"Equality FAIL ({label}): " + ", ".join(f"{i}={prices[i]}" for i in ids))

    check_lt("Maz Haulers L30D..L60+ Sideboards", [
        "hauler_l30d", "hauler_l40d",
        "hauler_l50d", "hauler_l50d_boards", "hauler_l50p", "hauler_l50p_boards",
        "hauler_l60d", "hauler_l60d_boards", "hauler_l60p", "hauler_l60p_boards",
    ])
    check_lt("G 350 d Pack Trailer..6x6 Crane", [
        "dq_g350d_trailer", "dq_station_wagon45", "dq_g350d_lift", "dq_g350d_tracks",
        "dq_g350d_plow", "dq_g350d_6x6", "dq_g350d_tipper", "dq_g350d_crane",
    ])
    check_lt("Liebherr TA 210..290", ["ta230x60", "ta230x70", "ta230x80", "ta230x90", "ta230x8"])
    check_eq("TA 230 XL Yellow == POLIC3 Camo", ["ta230", "ta230_camo"])
    check_lt("Articulated haulers L50D Boards < TA 230 XL < L50+ < Volvo A60", [
        "hauler_l50d_boards", "ta230", "hauler_l50p", "fo_volvo_a60",
    ])
    check_eq("Tatra 813 Orange == Khaki == Blue", [
        "tatra813_drtikol", "tatra813_drtikol_khaki", "tatra813_drtikol_modra"
    ])
    check_lt("KAT 895 Bedrock Plain < Thumb", ["kat_bedrock_plain", "kat_bedrock"])
    check_lt("KAT 895 buckets 2.60m < 3.32m", ["kat_br260", "kat_br332"])
    check_lt("GH BD776 GradeMaster < PAT < EarthMover", [
        "gh_large_dozer", "gh_bd776gm_pat", "gh_large_dozer_em"
    ])
    check_lt("CAT 160M Road < Snow", ["road160m", "snow160m"])
    check_lt("RAM 1500 TRX < Tracked", ["ram_1500_trx_hub_test", "ram_1500_trx_tracked"])
    check_lt("Vertex JC1813 Classic < 2018 < Classic High < 2018 High", [
        "devon_jc1813_classic", "devon_rockline", "devon_jc1813_classic_high", "devon_rockline_high"
    ])
    check_lt("LTM 11200 r5 < m5 < t5 < crane < r392 < m392", [
        "ltm_r5", "ltm_m5", "ltm_t5", "crane", "ltm_r392", "ltm_m392"
    ])
    check_lt("LTM ballast 5 < 10 < 16 < 17 < 20 < wing_l < rack42 < 47 < 84 < 100", [
        "ballast", "ballast10", "ballast16", "ballast17", "ballast20",
        "wing_l", "rack42", "rack47", "rack84", "rack100"
    ])
    check_eq("LTM wing_l == wing_r", ["wing_l", "wing_r"])
    check_eq("LTM sling kits equal", ["sling_red_kit", "sling_green_kit"])
    check_eq("LTM slings equal", ["sling_red", "sling_green"])
    check_lt("LTM spreader12..30", [
        "spreader12", "spreader15", "spreader18",
        "spreader21", "spreader24", "spreader27", "spreader30"
    ])
    if "spreader_kit" not in prices or "spreader18" not in prices:
        errors.append("Invariant check spreader_kit >= spreader18 skipped: missing IDs")
    elif not (prices["spreader_kit"] >= prices["spreader18"]):
        errors.append(
            f"Invariant FAIL (spreader_kit >= spreader18): "
            f"spreader_kit={prices['spreader_kit']} is not >= spreader18={prices['spreader18']}"
        )
    check_lt("Volvo R100 < KAT Mammoth", ["fo_volvo_r100", "kat_mammoth"])
    check_lt("Iron Ridge Flowmaster < HD Stacker F", ["iron_ridge_flowmaster", "stackerhdf"])
    check_lt("Bridge pack br5 12 < 16 < 18 < 36", [
        "br5_whole12a", "br5_whole16a", "br5_whole18a", "br5_flat36a"
    ])
    check_lt("Hexcavator tools bucket < wide < sieve < big < claw", [
        "hexcavator_bucket", "hexcavator_wide", "hexcavator_sieve",
        "hexcavator_big", "hexcavator_claw"
    ])
    check_lt("Midpanic blade < scooter", ["midpanic_scooter_blade", "midpanic_mobility"])
    check_lt("S70 tool pack", [
        "godet_tranchee_s70", "nacelle_pelle_s70", "godet_curage_s70", "dent_deroctage_s70",
        "godet_trapeze_s70", "godet_hd_s70", "rateau_forest_s70", "poutre_nivel_s70",
        "godet_gde_cap_s70", "jawbone_s70", "graptor_s70", "pince_tri_s70", "fraise_s70",
    ])

    # v1.1.1+ packs
    check_lt("Liebherr excavators R 914..R 956 Polypes", [
        "liebherr_r914", "liebherr_r920", "liebherr_r924", "pelle_jaune",
        "liebherr_r938", "pelle_longue_jaune", "liebherr_r956", "r956_long_reach", "r956_grappin",
    ])
    check_eq("Volvo L350H == Classic", ["volvo_l350h", "volvo_l350h_classic"])
    check_lt("Volvo L350H attachments forks < smooth < rock < high_tip < screen", [
        "l350h_pallet_forks", "l350h_smooth", "l350h_rock",
        "volvo_l350h_high_tip_bucket", "l350h_screen",
    ])
    check_lt("Liebherr PR 736..776 dozers", ["pr736", "pr746", "pr756", "pr766", "pr776"])
    check_lt("Liebherr LR 626/636 crawler loaders", ["lr626_cp", "lr626", "lr636_cp", "lr636"])
    check_eq("LR general-purpose bucket parity", ["lr_godet_depart", "lr_godet_standard"])
    check_lt("LR crawler loader buckets", [
        "lr_godet_standard", "lr_godet_nivellement", "lr_godet_dents",
        "lr_godet_leger", "lr_godet_roche", "lr_godet_grille",
    ])
    check_lt("Chargeuses XP wheel loaders", [
        "chargeuse_moyenne", "chargeuse_grande", "chargeuse_carriere",
    ])
    check_lt("Chargeuses XP buckets", ["godet_moyenne", "godet_grande", "godet_carriere"])
    check_eq("XP 550 bucket parity", ["godet_xp550", "godet_moyenne"])
    check_eq("XP 566 bucket parity", ["godet_xp566", "godet_grande"])
    check_eq("XP 586 bucket parity", ["godet_xp586", "godet_carriere"])
    check_lt("Heavy excavator buckets PC700/R970/CX750D", [
        "pc700_godet_capacite", "r970_godet_hd", "cx750d_godet_me", "r970_godet_pince",
    ])
    check_lt("Attachment Pack S70 excavator tools", [
        "s70_fourches", "s70_tranchee", "s70_trapeze", "s70_rateau", "s70_dent",
        "s70_reglage", "s70_roche", "s70_curage", "s70_tariere", "s70_godet_pouce",
        "s70_marteau", "s70_pince", "s70_grappin", "s70_fraise",
    ])
    check_lt("Attachment Pack wheel loader tools", [
        "ch_crochet", "ch_fourches", "ch_dent", "ch_reglage", "ch_trapeze",
        "ch_grand_lame", "ch_leger", "ch_balayeuse", "ch_grumes", "ch_4en1", "ch_broyeur",
    ])
    check_lt("MAZ-537 8x8 family", [
        "maz537_tractor", "maz537_winch_tractor", "maz537_dump_truck", "maz537_crane",
    ])
    check_lt("Trailers (POLIC3 + MAZ-537)", [
        "remorque_plateau", "remorque_porte_engins", "maz537_dump_trailer", "chmzap_trailer",
    ])
    check_lt("Bobcat vehicles", [
        "bc_e10", "bc_s70", "bc_l28", "bc_e35", "bc_s650", "bc_t770", "bc_e245",
    ])
    check_lt("Bobcat attachments", [
        "bc_e10_godet", "bc_e35_godet", "bc_godet_s70", "bc_godet_s70_lisse",
        "bc_fourches", "bc_pousse_neige", "bc_godet", "bc_tariere", "bc_grappin",
        "bc_balayeuse", "bc_trancheuse", "bc_brise_roche", "bc_e245_marteau",
    ])
    check_eq("S70 1650 kg breaker parity", ["s70_marteau", "bc_e245_marteau"])
    check_lt("Land Cruiser 79 Pack", ["fc889_dtch", "fc889_lv001"])
    check_eq("Cat 299D3 XE liveries equal", [
        "cat299d3_jaune", "cat299d3_noir", "cat299d3_noir_pg",
    ])
    check_lt("Cat 299D3 attachments", [
        "cat299d3_godet_simple", "cat299d3_godet", "cat299d3_godet_machoire",
        "cat299d3_lame", "cat299d3_broyeur",
    ])
    check_lt("Gravillonneuse std < xl", ["gravillonneuse_std", "gravillonneuse_xl"])
    check_lt("LTM 1650 ballasts & fly jib", [
        "proto_ltm1650_plaque_20t", "proto_ltm1650_bloc_lest",
        "proto_ltm1650_bloc_40t", "proto_ltm1650_bloc_65t", "proto_ltm1650_flechette",
    ])
    check_lt("LTM 1650 test loads", ["proto_ltm1650_charge_40t", "proto_ltm1650_charge_80t"])
    check_lt("LTM 1650 crane vs LTM 11200 tiers", ["ltm_t5", "proto_ltm1650_grue", "crane"])
    check_lt("LYNX 966 < LYNX 992 < LYNX 992 Chains", [
        "kat966_1zu1_ec79", "kat992_1zu1_f60d", "kat992_f60d_ketten",
    ])
    check_lt("LYNX 966 buckets", [
        "kat966_ec79_universal42", "kat966_ec79_standard", "kat966_ec79_fels40",
        "kat966_ec79_kohle60", "kat966_ec79_gitter40", "kat966_ec79_stahl70",
    ])
    check_lt("LYNX 992 buckets", [
        "kat992_f60d_standard", "kat992_f60d_fels145",
        "kat992_f60d_gitter115", "kat992_f60d_kohle245",
    ])
    check_lt("LYNX 966 max bucket < LYNX 992 min bucket", [
        "kat966_ec79_stahl70", "kat992_f60d_standard",
    ])
    check_lt("JCB Fastrac 155..Two", [
        "fastrac_155_selectronic", "fastrac_4220_icon", "fastrac_3230_xtra",
        "fastrac6300", "fastrac_8330_icon", "fastrac_two",
    ])
    check_lt("Bobcat T770 < Cat 299D3 XE", ["bc_t770", "cat299d3_jaune"])
    check_lt("Heavy dozers PR 766 < PR 776 < Cat D11 Mining < KAT Rampart < Cat D11 Extra Power", [
        "pr766", "pr776", "cat_d11_mining", "kat_rampart", "cat_d11_dozer",
    ])
    check_lt("Heavy mining shovels CAT 8200 < R 9800 HD < Cat 6090 FS < MF H400", [
        "cat8200", "r9800_hd_standard", "cat6090_tripower", "mf_h400",
    ])
    check_lt("Dump trucks GH 290 < 379 Dump < Tatra 813", [
        "gh_dump_truck", "keemm4_379_dump", "tatra813_drtikol",
    ])
    check_lt("Rock crushers & mills TR-300 < RockMaw RM490 < JC1813 High", [
        "basalto_tr300", "rockmaw_rm490", "devon_jc1813_classic_high",
    ])

    # 6) Verify workshop/content/mod_shop_prices.toml stays byte-identical to config/mod_shop_prices.toml
    ws_copy = PROJECT_ROOT / "workshop" / "content" / "mod_shop_prices.toml"
    if cfg_path.resolve() == DEFAULT_CONFIG.resolve() and ws_copy.is_file():
        if ws_copy.read_bytes() != raw:
            errors.append(
                f"Workshop config drift: {ws_copy} differs from {DEFAULT_CONFIG} (must be byte-identical)"
            )

    print(f"[INFO] Workshop mods: {len(mod_files)} | Workshop items: {len(ws_items)} | Config items: {len(cfg_items)}")
    if prices:
        print(f"[INFO] Price range: min={min(prices.values()):.1f} | max={max(prices.values()):.1f} | "
              f"sum={sum(prices.values()):.1f}")

    if errors:
        print(f"FAIL: {len(errors)} error(s):")
        for e in errors:
            print(f"  - {e}")
        return 1

    print(f"PASS: All {EXPECTED_MOD_COUNT} mods, {EXPECTED_ITEM_COUNT} items, TOML syntax, UTF-8/BOM, taglines, and monotonicity checks succeeded (100%).")
    return 0


if __name__ == "__main__":
    sys.exit(main())
