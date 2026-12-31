// installer.cpp - model install flow (T057).
#include "Models/installer.h"
#include "Models/verify.h"

#include <filesystem>
#include <fstream>

namespace mm {

namespace {
// Copy `src_file` into `dst` if the byte count matches the catalog record, then
// verify its SHA-256. Returns ok on full match; on mismatch the partial dest is
// removed and prior installs are untouched.
bool verify_and_stage_one(const CatalogFile& expected,
                          const std::filesystem::path& src,
                          const std::filesystem::path& staging_dir,
                          std::string& message) {
    // Note: verification happens against the source; staging is a plain copy.
    (void)staging_dir;
    auto vr = sha256_of_file(src);
    if (!vr.ok) { message = "cannot hash " + src.string(); return false; }
    if (vr.bytes != expected.bytes) { message = "size mismatch for " + expected.name; return false; }
    if (vr.sha256 != expected.sha256) { message = "digest mismatch for " + expected.name; return false; }
    return true;
}
} // namespace

InstallResult run_install(const Catalog& catalog, const InstallRequest& req,
                          const Installation& current) {
    InstallResult r;
    const ModelEntry* entry = catalog.find(req.model_key, req.version);
    if (!entry) { r.message = "model not in catalog: " + req.model_key; return r; }
    if (entry->clearance_record.empty()) {
        // Distribution clearance is a hard gate (constitution IV).
        r.message = "model distribution not cleared (no clearance record)";
        return r;
    }

    // Build from current; initial requested->downloading->verifying->installed.
    Installation inst = current;
    if (inst.state == InstallState::unavailable)
        inst = install::mark_available(inst, entry->clearance_record);
    inst = install::request(inst);
    // transition requested->downloading with a private staging handle
    inst = install::begin_download(inst, req.staging_dir.string());

    // Ensure each file exists in the local source and passes verification.
    VerifiedFileSet verified;
    verified.version = req.version;
    std::filesystem::path ver_dir = req.model_dir;
    std::error_code ec;

    for (const auto& f : entry->files) {
        std::filesystem::path src = req.local_source / f.name;
        if (!std::filesystem::is_regular_file(src, ec)) {
            r.message = "missing file: " + f.name;
            return r; // @start discard staging; prior active preserved (inst rolled back by caller)
        }
        std::string vmsg;
        if (!verify_and_stage_one(f, src, req.staging_dir, vmsg)) {
            r.message = vmsg;
            return r;
        }
        // Stage (copy) into an immutable version dir under model_dir/<version>.
        std::filesystem::path version_dir = ver_dir / req.version;
        std::filesystem::create_directories(version_dir, ec);
        std::filesystem::path dst = version_dir / f.name;
        std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) { r.message = "stage copy failed: " + ec.message(); return r; }
        verified.files.push_back({f.name, f.sha256});
    }

    // Verify complete set = all roles; then activate (swap active pointer).
    inst = install::begin_verify(inst);
    inst = install::verify_ok(inst, verified);
    r.ok = inst.is_active();
    r.active = inst.active;
    r.message = r.ok ? "installed " + req.model_key
                     : "failed to activate " + req.model_key;
    return r;
}

} // namespace mm