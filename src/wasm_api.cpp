// IDS-Bolt — exported C ABI for WebAssembly (browser / Node).
// Runs the exact same C++17 engine as the CLI on in-memory buffers; no filesystem, no network.
#include <cstdint>
#include <cstring>
#include <string>
#include "report.hpp"

using namespace ifcbolt;

namespace {
uint32_t gMaxFailures = 100;  // 0 = unlimited
uint32_t gMaxFileMb = 200;    // 0 = unlimited
}  // namespace

extern "C" {

// Configure the WASM reactor (single-threaded, per instance). Defaults: 100 failures, 200 MB.
void idsbolt_wasm_set_max_failures(uint32_t maxFailures) { gMaxFailures = maxFailures; }
void idsbolt_wasm_set_max_file_mb(uint32_t maxMb) { gMaxFileMb = maxMb; }

// Validate `ids` (IDS 1.0 XML) against `ifc` (STEP/IFC bytes).
// Returns 0 = all specs pass, 1 = some spec fails, 2 = input/parse error.
// Writes the deterministic JSON report (rc 0/1) or the error text (rc 2) into `out` when it fits.
// `*outLen` always receives the full output length (bytes needed), so callers can retry with a bigger buffer.
int idsbolt_wasm_check(const char* ifcLabel, const char* ifc, uint32_t ifcLen,
                       const char* idsLabel, const char* ids, uint32_t idsLen,
                       char* out, uint32_t outCap, uint32_t* outLen,
                       uint32_t* entities, uint32_t* specsTotal, uint32_t* specsPassed,
                       uint32_t* specsFailed) {
  std::string labelModel = ifcLabel ? std::string(ifcLabel) : std::string("model.ifc");
  std::string labelIds = idsLabel ? std::string(idsLabel) : std::string("specification.ids");
  std::string result;
  int rc = 2;
  uint32_t ent = 0, total = 0, passed = 0, failed = 0;

  IdsDocument doc;
  std::string err;
  {
    IdsParser ip;
    if (!ids || !ip.parseString(std::string(ids, idsLen), doc, err)) {
      result = "error: IDS parse failed: " + (ids ? err : std::string("missing IDS content"));
    } else {
      Model model;
      StepParser sp(model);
      sp.setMaxBytes(gMaxFileMb == 0 ? 0ull : static_cast<uint64_t>(gMaxFileMb) * 1024ull * 1024ull);
      if (!ifc || !sp.parseBytes(ifc, ifcLen, err)) {
        std::string prefix = "error: IFC parse failed: ";
        if (ifc && err.rfind("IFC file too large", 0) == 0) result = "error: " + err;
        else result = prefix + (ifc ? err : std::string("missing IFC content"));
      } else {
        Evaluator ev(model, doc, gMaxFailures);
        Evaluator::Result res = ev.run();
        ent = model.countEntities();
        total = static_cast<uint32_t>(res.specs.size());
        failed = static_cast<uint32_t>(res.failedCount);
        passed = total - failed;
        rc = res.passed ? 0 : 1;
        result = makeJson(labelModel, labelIds, model, doc, res, 0.0);
      }
    }
  }
  if (outLen) *outLen = static_cast<uint32_t>(result.size());
  if (out && outCap > 0) {
    size_t n = result.size() < outCap ? result.size() : static_cast<size_t>(outCap);
    std::memcpy(out, result.data(), n);
  }
  if (entities) *entities = ent;
  if (specsTotal) *specsTotal = total;
  if (specsPassed) *specsPassed = passed;
  if (specsFailed) *specsFailed = failed;
  return rc;
}

// ABI version probe (useful for smoke tests). v2 adds GlobalId failures, failure limits and file-size guards.
uint32_t idsbolt_abi_version() { return 2; }

}  // extern "C"
