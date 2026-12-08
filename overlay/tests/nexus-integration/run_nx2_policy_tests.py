"""Exercise the changed NX2 branches with deterministic service and allocator failures."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
lib = root / "libraries/libstratosphere/source"
fs = (root / "stratosphere/ams_mitm/source/fs_mitm/fs_mitm_service.cpp").read_text()
driver = (lib/"fssystem/fssystem_nca_file_system_driver.cpp").read_text()
cache = (lib/"fssystem/fssystem_read_only_block_cache_storage.hpp").read_text()
reporter = (lib/"erpt/srv/erpt_srv_reporter.cpp").read_text()
erpt_init = (lib/"erpt/srv/erpt_srv_main.cpp").read_text()

def body(text, marker):
    start = text.index("{", text.index(marker))
    level = 1
    end = start + 1
    while level:
        level += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]

guard = "ForwardNativeAmRequest(m_client_info)"
for command in ("OpenFileSystemWithId", "OpenDataFileSystemByProgramId", "GetRightsIdAndKeyGenerationByPath",
                "GetProgramId", "OpenDataStorageByProgramId"):
    method = body(fs, "Result FsMitmService::"+command+"(")
    assert method.index(guard) < method.index("Fwd(")
assert guard not in body(fs, "Result FsMitmService::OpenDataStorageByCurrentProcess(")
allocation = driver.split("/* Determine buffer sizes. */",1)[1].split("/* Create the master hash storage. */",1)[0]
assert "verification_storage->Initialize" in driver and "std::move(verification_storage)" in driver
settings = erpt_init.split("u8 discard = 0;",1)[1].split("R_ABORT_UNLESS(time::Initialize",1)[0]
fixture = Path(__file__).with_name("nx2_policy_tests.cpp.in").read_text()
for marker, code in {
    "AM_POLICY": body(fs,"bool ForwardNativeAmRequest("),
    "ALLOCATE": allocation,
    "CACHE_READ": body(cache,"virtual Result Read("),
    "CACHE_WRITE": body(cache,"virtual Result Write("),
    "ERPT_SETTING": settings,
    "ERPT_DISCARD": body(reporter,"if (s_discard_new_reports)"),
}.items():
    assert fixture.count("@"+marker+"@") == 1
    fixture = fixture.replace("@"+marker+"@",code)
with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    (tmp/"test.cpp").write_text(fixture)
    subprocess.run(["g++","-std=c++20","-O2","-Wall","-Werror","-fsanitize=undefined",
                    tmp/"test.cpp","-o",tmp/"test"],check=True)
    subprocess.run([tmp/"test"],check=True)
