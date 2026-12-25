"""Dirt Town Steam Workshop uploader (AppID 5275590).

Uses G:\\Steam\\steamapps\\common\\Dirt Town\\steam_api64.dll (ISteamUGC v018).
POLICY CHECK: strictly refuses .exe/scripts and any .dll except root-level VERSION.dll
(with optional --expected-dll-sha256 verification against the CI-attested release).
"""
import ctypes as C
import hashlib
import os
import sys
import time

APP_ID = 5275590
CREATE_ITEM_RESULT = 3403         # CreateItemResult_t::k_iCallback
SUBMIT_ITEM_UPDATE_RESULT = 3404  # SubmitItemUpdateResult_t::k_iCallback
ADD_UGC_DEPENDENCY_RESULT = 3412  # AddUGCDependencyResult_t::k_iCallback
E_RESULT_OK = 1                   # k_EResultOK
E_RESULT_DUPLICATE_REQUEST = 29   # k_EResultDuplicateRequest
VISIBILITY = {"public": 0, "friendsOnly": 1, "private": 2, "unlisted": 3}
FORBIDDEN_EXTS = {
    ".dll", ".exe", ".bat", ".cmd", ".ps1", ".vbs", ".scr", ".com",
    ".msi", ".hta", ".js", ".jse", ".wsf", ".wsh", ".lnk", ".pif",
    ".sys", ".drv", ".ocx", ".cpl", ".reg", ".jar", ".pyz",
}


class CreateItemResult(C.Structure):
    _fields_ = [("result", C.c_int32), ("item", C.c_uint64), ("legal", C.c_bool)]


class SubmitItemUpdateResult(C.Structure):
    _fields_ = [("result", C.c_int32), ("legal", C.c_bool), ("item", C.c_uint64)]


class AddUGCDependencyResult(C.Structure):
    _fields_ = [("result", C.c_int32), ("item", C.c_uint64), ("child", C.c_uint64)]


def fail(msg):
    print("FAILED:", msg, flush=True)
    sys.exit(1)


def read_page(path):
    page, lines = {"id": None, "title": "", "visibility": "public"}, []
    with open(path, encoding="utf-8") as f:
        for raw in f:
            line = raw.rstrip("\r\n")
            if not line or line.startswith("#") or line.startswith("//"):
                continue
            key, _, val = line.partition("=")
            if key == "description":
                lines.append(val)
            elif key in ("id", "title", "visibility"):
                page[key] = val.strip()
    page["description"] = "\n".join(lines)
    title_bytes = len(page["title"].encode("utf-8"))
    if title_bytes > 128:
        fail(f"{path}: title too long ({title_bytes} bytes > 128 UTF-8 limit)")
    byte_len = len(page["description"].encode("utf-8"))
    if byte_len > 7999:
        fail(f"{path}: description too long ({byte_len} bytes > 7999 UTF-8 limit)")
    print(f"Loaded {os.path.basename(path)}: title_bytes={title_bytes}, desc_bytes={byte_len}", flush=True)
    return page


def verify_content_policy(content_dir, expected_dll_sha256=None):
    found_version_dll = None
    for root, _, files in os.walk(content_dir):
        for fn in files:
            full_path = os.path.join(root, fn)
            rel = os.path.relpath(full_path, content_dir).replace("\\", "/")
            ext = os.path.splitext(fn)[1].lower()
            if ext == ".dll":
                if rel.lower() != "version.dll":
                    fail(f"POLICY VIOLATION: unexpected DLL {full_path} in Workshop content (only root VERSION.dll allowed)!")
                with open(full_path, "rb") as f:
                    raw = f.read()
                if len(raw) < 0x100 or raw[:2] != b"MZ":
                    fail(f"INVALID DLL: {full_path} is not a valid PE binary")
                sha = hashlib.sha256(raw).hexdigest().upper()
                if expected_dll_sha256 and sha != expected_dll_sha256.upper():
                    fail(f"VERSION.dll SHA-256 mismatch: got {sha}, expected {expected_dll_sha256.upper()}")
                found_version_dll = (full_path, len(raw), sha)
                continue
            if ext in FORBIDDEN_EXTS:
                fail(f"POLICY VIOLATION: forbidden file {full_path} in Workshop content!")
    if expected_dll_sha256 and not found_version_dll:
        fail(f"Expected VERSION.dll (SHA-256={expected_dll_sha256.upper()}) not found in {content_dir}")
    if found_version_dll:
        print(
            f"Policy check PASS: verified root VERSION.dll ({found_version_dll[1]} B, SHA-256={found_version_dll[2]}), "
            f"zero other executables/scripts in {content_dir}",
            flush=True,
        )
    else:
        print(f"Policy check PASS: zero forbidden executables/DLLs in {content_dir}", flush=True)


def init_steam():
    dll_dir = r"G:\Steam\steamapps\common\Dirt Town"
    os.environ["SteamAppId"] = str(APP_ID)
    os.environ["SteamGameId"] = str(APP_ID)
    os.add_dll_directory(dll_dir)
    api = C.CDLL(os.path.join(dll_dir, "steam_api64.dll"))
    u64, ptr = C.c_uint64, C.c_void_p
    for name, res, args in [
        ("SteamAPI_InitFlat", C.c_int, [C.c_char_p]),
        ("SteamAPI_RunCallbacks", None, []),
        ("SteamAPI_Shutdown", None, []),
        ("SteamAPI_SteamUGC_v018", ptr, []),
        ("SteamAPI_SteamUtils_v010", ptr, []),
        ("SteamAPI_ISteamUtils_GetAppID", C.c_uint32, [ptr]),
        ("SteamAPI_ISteamUGC_CreateItem", u64, [ptr, C.c_uint32, C.c_int]),
        ("SteamAPI_ISteamUGC_StartItemUpdate", u64, [ptr, C.c_uint32, u64]),
        ("SteamAPI_ISteamUGC_SetItemUpdateLanguage", C.c_bool, [ptr, u64, C.c_char_p]),
        ("SteamAPI_ISteamUGC_SetItemTitle", C.c_bool, [ptr, u64, C.c_char_p]),
        ("SteamAPI_ISteamUGC_SetItemDescription", C.c_bool, [ptr, u64, C.c_char_p]),
        ("SteamAPI_ISteamUGC_SetItemVisibility", C.c_bool, [ptr, u64, C.c_int]),
        ("SteamAPI_ISteamUGC_SetItemContent", C.c_bool, [ptr, u64, C.c_char_p]),
        ("SteamAPI_ISteamUGC_SetItemPreview", C.c_bool, [ptr, u64, C.c_char_p]),
        ("SteamAPI_ISteamUGC_SubmitItemUpdate", u64, [ptr, u64, C.c_char_p]),
        ("SteamAPI_ISteamUGC_AddDependency", u64, [ptr, u64, u64]),
        ("SteamAPI_ISteamUtils_IsAPICallCompleted", C.c_bool, [ptr, u64, C.POINTER(C.c_bool)]),
        ("SteamAPI_ISteamUtils_GetAPICallResult", C.c_bool, [ptr, u64, ptr, C.c_int, C.c_int, C.POINTER(C.c_bool)]),
        ("SteamAPI_ISteamUtils_GetAPICallFailureReason", C.c_int, [ptr, u64]),
    ]:
        fn = getattr(api, name)
        fn.restype, fn.argtypes = res, args

    err_buf = C.create_string_buffer(1024)
    init_res = api.SteamAPI_InitFlat(err_buf)
    if init_res != 0:
        fail(f"SteamAPI_InitFlat failed (code={init_res}): {err_buf.value.decode('utf-8', 'replace')}")
    ugc = api.SteamAPI_SteamUGC_v018()
    utils = api.SteamAPI_SteamUtils_v010()
    if not ugc or not utils or api.SteamAPI_ISteamUtils_GetAppID(utils) != APP_ID:
        api.SteamAPI_Shutdown()
        fail("SteamAPI AppID mismatch")
    return api, ugc, utils


def wait_call(api, utils, call, struct_cls, callback_id, label):
    failed = C.c_bool()
    deadline = time.time() + 180
    while time.time() < deadline:
        api.SteamAPI_RunCallbacks()
        if api.SteamAPI_ISteamUtils_IsAPICallCompleted(utils, call, C.byref(failed)):
            if failed.value:
                reason = api.SteamAPI_ISteamUtils_GetAPICallFailureReason(utils, call)
                fail(f"{label}: Steam API call failed (reason={reason})")
            res = struct_cls()
            if not api.SteamAPI_ISteamUtils_GetAPICallResult(utils, call, C.byref(res), C.sizeof(res), callback_id, C.byref(failed)):
                fail(f"{label}: GetAPICallResult failed")
            return res
        time.sleep(0.2)
    fail(f"{label}: timed out waiting for Steam")


def read_dependencies(path, self_wid=None):
    if not os.path.isfile(path):
        fail(f"Missing dependencies file: {path}")
    deps = []
    seen = set()
    self_int = int(self_wid) if self_wid is not None else None
    with open(path, encoding="utf-8-sig") as f:
        for lineno, raw in enumerate(f, 1):
            stripped = raw.split("#", 1)[0].strip()
            if not stripped:
                continue
            if not (stripped.isascii() and stripped.isdigit()):
                fail(f"{path}:{lineno}: invalid dependency Workshop ID {stripped!r} (expected positive integer)")
            dep = int(stripped)
            if dep <= 0:
                fail(f"{path}:{lineno}: invalid dependency Workshop ID {dep} (must be > 0)")
            if self_int is not None and dep == self_int:
                print(f"WARNING: skipping self-dependency WID={dep} at {path}:{lineno}", flush=True)
                continue
            if dep in seen:
                continue
            seen.add(dep)
            deps.append(dep)
    if not deps:
        fail(f"{path}: dependencies list is empty")
    print(f"Loaded {os.path.basename(path)}: {len(deps)} unique dependency WID(s)", flush=True)
    return deps


def sync_dependencies(api, ugc, utils, wid, deps):
    filtered_deps = []
    for dep in deps:
        if dep == wid:
            print(f"WARNING: skipping self-dependency WID={dep}", flush=True)
            continue
        filtered_deps.append(dep)
    deps = filtered_deps
    total = len(deps)
    ok_count = 0
    added_count = 0
    dup_count = 0
    failed_items = []
    print(f"Syncing {total} optional Workshop dependencies for WID={wid}...", flush=True)
    for idx, dep in enumerate(deps, 1):
        call = api.SteamAPI_ISteamUGC_AddDependency(ugc, wid, dep)
        if not call:
            msg = f"AddDependency({dep}) returned 0 (invalid SteamAPICall_t)"
            print(f"  [{idx}/{total}] FAIL {dep}: {msg}", flush=True)
            failed_items.append((dep, msg))
        else:
            res = wait_call(api, utils, call, AddUGCDependencyResult, ADD_UGC_DEPENDENCY_RESULT, f"AddDependency({dep})")
            if res.result == E_RESULT_OK:
                ok_count += 1
                added_count += 1
                print(f"  [{idx}/{total}] OK (added) {dep}", flush=True)
            elif res.result == E_RESULT_DUPLICATE_REQUEST:
                ok_count += 1
                dup_count += 1
                print(f"  [{idx}/{total}] OK (already linked) {dep}", flush=True)
            else:
                msg = f"EResult={res.result}"
                print(f"  [{idx}/{total}] FAIL {dep}: {msg}", flush=True)
                failed_items.append((dep, msg))
        if idx < total:
            time.sleep(0.15)
    print(
        f"Dependencies synced: {ok_count}/{total} OK "
        f"(added={added_count}, already={dup_count}, failed={len(failed_items)})",
        flush=True,
    )
    if failed_items:
        summary = ", ".join(f"{dep} ({msg})" for dep, msg in failed_items)
        fail(f"Failed to sync {len(failed_items)}/{total} dependencies: {summary}")


def main():
    usage = (
        "Usage: dt_wsupload.py <workshop_dir> <change_note> "
        "[--desc-only] [--expected-dll-sha256 HEX] [--deps] [--deps-only] [--deps-file PATH]"
    )
    if len(sys.argv) < 2:
        fail(usage)
    ws_dir = os.path.abspath(sys.argv[1])
    rest = sys.argv[2:]
    has_change_note = bool(rest and not rest[0].startswith("--"))
    if has_change_note:
        change_note = rest[0]
        extra = rest[1:]
    else:
        change_note = ""
        extra = rest

    desc_only = False
    deps_flag = False
    deps_only = False
    deps_file = None
    expected_dll_sha256 = None
    idx = 0
    while idx < len(extra):
        arg = extra[idx]
        if arg == "--desc-only":
            desc_only = True
        elif arg == "--deps":
            deps_flag = True
        elif arg == "--deps-only":
            deps_only = True
        elif arg == "--deps-file":
            if idx + 1 >= len(extra):
                fail("--deps-file requires a path argument")
            idx += 1
            deps_file = extra[idx].strip()
            if not deps_file:
                fail("--deps-file requires a non-empty path")
        elif arg == "--expected-dll-sha256":
            if idx + 1 >= len(extra):
                fail("--expected-dll-sha256 requires a HEX argument")
            idx += 1
            expected_dll_sha256 = extra[idx].strip()
        else:
            fail(f"Unknown argument: {arg}")
        idx += 1

    if desc_only and deps_only:
        fail("Cannot combine --desc-only and --deps-only")
    if not deps_only and not has_change_note:
        fail(usage)

    sync_deps = deps_flag or deps_only or (deps_file is not None)
    deps_path = os.path.abspath(deps_file) if deps_file else os.path.join(ws_dir, "dependencies.txt")

    content_dir = os.path.join(ws_dir, "content")
    preview_path = os.path.join(ws_dir, "preview.jpg")
    en_path = os.path.join(ws_dir, "workshop_en.txt")
    ru_path = os.path.join(ws_dir, "workshop_ru.txt")
    id_file = os.path.join(ws_dir, "workshop_id.txt")

    en_page = None
    ru_page = None
    if not deps_only:
        if not desc_only:
            if not os.path.isdir(content_dir):
                fail(f"Missing content dir: {content_dir}")
            if not os.path.isfile(preview_path):
                fail(f"Missing preview: {preview_path}")
            if os.path.getsize(preview_path) >= 1024 * 1024:
                fail(f"preview.jpg >= 1 MiB ({os.path.getsize(preview_path)} bytes)")
            verify_content_policy(content_dir, expected_dll_sha256=expected_dll_sha256)

        en_page = read_page(en_path)
        ru_page = read_page(ru_path)

    wid = None
    if os.path.isfile(id_file):
        with open(id_file, encoding="utf-8") as f:
            txt = f.read().strip()
        if txt.isdigit():
            wid = int(txt)

    if deps_only and wid is None:
        fail("--deps-only requires existing workshop_id.txt")
    if desc_only and wid is None:
        fail("--desc-only requires existing workshop_id.txt")

    deps = read_dependencies(deps_path, wid) if sync_deps else []

    api, ugc, utils = init_steam()
    try:
        if not deps_only:
            if wid is None:
                print("Creating new Steam Workshop item for Dirt Town (AppID 5275590)...", flush=True)
                call = api.SteamAPI_ISteamUGC_CreateItem(ugc, APP_ID, 0)
                if not call:
                    fail("CreateItem returned 0 (invalid SteamAPICall_t)")
                res = wait_call(api, utils, call, CreateItemResult, CREATE_ITEM_RESULT, "CreateItem")
                if res.result != 1:
                    fail(f"CreateItem failed with EResult={res.result}")
                if res.legal:
                    print("WARNING: Steam reports user must accept the Workshop Legal Agreement (res.legal=True)!", flush=True)
                wid = int(res.item)
                with open(id_file, "w", encoding="utf-8") as f:
                    f.write(str(wid) + "\n")
                print(f"Created Workshop ID: {wid}", flush=True)

            def require_ok(ok, label):
                if not ok:
                    fail(f"{label} returned False")

            # 1. English (+ content + preview unless --desc-only)
            upd = api.SteamAPI_ISteamUGC_StartItemUpdate(ugc, APP_ID, wid)
            if not upd:
                fail("StartItemUpdate(EN) returned 0 (invalid UGCUpdateHandle_t)")
            require_ok(api.SteamAPI_ISteamUGC_SetItemUpdateLanguage(ugc, upd, b"english"), "SetItemUpdateLanguage(EN)")
            require_ok(api.SteamAPI_ISteamUGC_SetItemTitle(ugc, upd, en_page["title"].encode("utf-8")), "SetItemTitle(EN)")
            require_ok(api.SteamAPI_ISteamUGC_SetItemDescription(ugc, upd, en_page["description"].encode("utf-8")), "SetItemDescription(EN)")
            if not desc_only:
                require_ok(api.SteamAPI_ISteamUGC_SetItemVisibility(ugc, upd, VISIBILITY.get(en_page["visibility"], 0)), "SetItemVisibility(EN)")
                require_ok(api.SteamAPI_ISteamUGC_SetItemContent(ugc, upd, content_dir.encode("utf-8")), "SetItemContent(EN)")
                require_ok(api.SteamAPI_ISteamUGC_SetItemPreview(ugc, upd, preview_path.encode("utf-8")), "SetItemPreview(EN)")
            call = api.SteamAPI_ISteamUGC_SubmitItemUpdate(ugc, upd, (b"" if desc_only else change_note.encode("utf-8")))
            if not call:
                fail("SubmitItemUpdate(EN) returned 0 (invalid SteamAPICall_t)")
            res = wait_call(api, utils, call, SubmitItemUpdateResult, SUBMIT_ITEM_UPDATE_RESULT, "SubmitItemUpdate(EN)")
            if res.result != 1:
                fail(f"SubmitItemUpdate(EN) failed with EResult={res.result}")
            if res.legal:
                print("WARNING: Steam reports user must accept the Workshop Legal Agreement (res.legal=True)!", flush=True)
            print(f"EN {'description-only' if desc_only else 'update + content + preview'} uploaded OK (WID={wid})", flush=True)

            # 2. Russian localized title & description
            upd_ru = api.SteamAPI_ISteamUGC_StartItemUpdate(ugc, APP_ID, wid)
            if not upd_ru:
                fail("StartItemUpdate(RU) returned 0 (invalid UGCUpdateHandle_t)")
            require_ok(api.SteamAPI_ISteamUGC_SetItemUpdateLanguage(ugc, upd_ru, b"russian"), "SetItemUpdateLanguage(RU)")
            require_ok(api.SteamAPI_ISteamUGC_SetItemTitle(ugc, upd_ru, ru_page["title"].encode("utf-8")), "SetItemTitle(RU)")
            require_ok(api.SteamAPI_ISteamUGC_SetItemDescription(ugc, upd_ru, ru_page["description"].encode("utf-8")), "SetItemDescription(RU)")
            call_ru = api.SteamAPI_ISteamUGC_SubmitItemUpdate(ugc, upd_ru, b"" if desc_only else b"Add Russian localization")
            if not call_ru:
                fail("SubmitItemUpdate(RU) returned 0 (invalid SteamAPICall_t)")
            res_ru = wait_call(api, utils, call_ru, SubmitItemUpdateResult, SUBMIT_ITEM_UPDATE_RESULT, "SubmitItemUpdate(RU)")
            if res_ru.result != 1:
                fail(f"SubmitItemUpdate(RU) failed with EResult={res_ru.result}")
            if res_ru.legal:
                print("WARNING: Steam reports user must accept the Workshop Legal Agreement (res_ru.legal=True)!", flush=True)
            print(f"RU localization uploaded OK (WID={wid})", flush=True)

        if sync_deps:
            sync_dependencies(api, ugc, utils, wid, deps)

        print(
            f"ALL DONE{' (deps-only)' if deps_only else ''}: "
            f"https://steamcommunity.com/sharedfiles/filedetails/?id={wid}",
            flush=True,
        )
    finally:
        api.SteamAPI_Shutdown()


if __name__ == "__main__":
    main()
