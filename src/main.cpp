// IDS-Bolt — 100% local, zero-dependency buildingSMART IDS 1.0 validator (C++17).
// Usage: idsbolt check <model.ifc> <specification.ids> [--json out.json] [--html out.html]
//        [--sarif out.sarif] [--max-failures N] [--max-mb N] [--strict-version] [--quiet]
#include <chrono>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include "report.hpp"

using namespace ifcbolt;

static const char* kVersion = "1.1.0";

static bool writeFile(const std::string& path, const std::string& content, std::string& err) {
  std::ofstream f(path, std::ios::binary);
  if (!f) { err = "cannot write " + path; return false; }
  f.write(content.data(), (std::streamsize)content.size());
  if (!f) { err = "write failed for " + path; return false; }
  return true;
}

static bool parseUint32(const std::string& s, uint32_t& out) {
  if (s.empty()) return false;
  uint64_t v = 0;
  for (char c : s) {
    if (c < '0' || c > '9') return false;
    v = v * 10 + static_cast<uint64_t>(c - '0');
    if (v > UINT32_MAX) return false;
  }
  out = static_cast<uint32_t>(v);
  return true;
}

static void usage() {
  std::cerr << "IDS-Bolt " << kVersion << " — local buildingSMART IDS 1.0 validator\n"
               "Usage:\n"
               "  idsbolt check <model.ifc> <specification.ids> [--json out.json] [--html out.html]\n"
               "                [--sarif out.sarif] [--max-failures N] [--max-mb N]\n"
               "                [--strict-version] [--quiet]\n"
               "  idsbolt version\n"
               "Options:\n"
               "  --json <path>        write deterministic JSON report (failures include GlobalId, #STEP id, IFC type)\n"
               "  --html <path>        write self-contained printable HTML report\n"
               "  --sarif <path>       write SARIF 2.1.0 results (one rule per specification, one result per failure)\n"
               "  --max-failures N     limit returned failure details (default 100; 0 = unlimited for full exports/audits)\n"
               "  --max-mb N           reject IFC files larger than N MB before parsing (default 200; 0 = unlimited)\n"
               "  --strict-version     drop specifications whose ifcVersion does not match the model schema\n"
               "                       (exit 2 if no specification remains)\n"
               "  --quiet, -q          suppress the human-readable summary on stdout\n"
               "Exit codes: 0 = all specifications pass, 1 = one or more specifications fail, 2 = input/usage error.\n";
}

static int runMain(int argc, char** argv) {
  if (argc < 2) { usage(); return 2; }
  std::string cmd = argv[1];
  if (cmd == "version" || cmd == "--version") { std::cout << "ids-bolt " << kVersion << " (IDS 1.0, IFC2X3/IFC4/IFC4X3_ADD2)\n"; return 0; }
  if (cmd == "-h" || cmd == "--help" || cmd == "help") { usage(); return 0; }
  if (cmd != "check") { std::cerr << "error: unknown command '" << cmd << "'\n"; usage(); return 2; }
  std::vector<std::string> pos;
  std::string jsonOut, htmlOut, sarifOut;
  bool strictVersion = false, quiet = false;
  uint32_t maxFailures = 100, maxMb = 200;
  for (int i = 2; i < argc; ++i) {
    std::string a = argv[i];
    if (a == "--json" && i + 1 < argc) jsonOut = argv[++i];
    else if (a == "--html" && i + 1 < argc) htmlOut = argv[++i];
    else if (a == "--sarif" && i + 1 < argc) sarifOut = argv[++i];
    else if (a == "--max-failures" && i + 1 < argc) {
      if (!parseUint32(argv[++i], maxFailures)) { std::cerr << "error: --max-failures expects a non-negative integer\n"; return 2; }
    } else if (a == "--max-mb" && i + 1 < argc) {
      if (!parseUint32(argv[++i], maxMb)) { std::cerr << "error: --max-mb expects a non-negative integer\n"; return 2; }
    }
    else if (a == "--strict-version") strictVersion = true;
    else if (a == "--quiet" || a == "-q") quiet = true;
    else if (a == "--help" || a == "-h") { usage(); return 0; }
    else if (!a.empty() && a[0] == '-') { std::cerr << "error: unknown option " << a << "\n"; return 2; }
    else pos.push_back(a);
  }
  if (pos.size() != 2) { std::cerr << "error: expected <model.ifc> <specification.ids>\n"; usage(); return 2; }
  auto t0 = std::chrono::steady_clock::now();
  IdsDocument doc;
  {
    IdsParser ip;
    std::string err;
    if (!ip.parseFile(pos[1], doc, err)) { std::cerr << "error: IDS parse failed: " << err << "\n"; return 2; }
  }
  Model model;
  {
    StepParser sp(model);
    sp.setMaxBytes(maxMb == 0 ? 0ull : static_cast<uint64_t>(maxMb) * 1024ull * 1024ull);
    std::string err;
    if (!sp.parseFile(pos[0], err)) { std::cerr << "error: IFC parse failed: " << err << "\n"; return 2; }
  }
  // Optional strict schema-version filtering (disabled by default, matching the IDS reference behaviour).
  if (strictVersion) {
    const bool hadSpecs = !doc.specifications.empty();
    std::vector<Specification> kept;
    for (auto& sp : doc.specifications) {
      bool match = sp.ifcVersions.empty();
      for (const auto& v : sp.ifcVersions) {
        std::string u = upStr(v);
        if (u == model.schemaId || (model.schemaId == "IFC4X3_ADD2" && u.rfind("IFC4X3", 0) == 0) ||
            (model.schemaId == "IFC4" && u == "IFC4")) { match = true; break; }
      }
      if (match) kept.push_back(sp);
    }
    if (kept.empty() && hadSpecs) {
      std::cerr << "error: --strict-version: no specification applies to model schema " << model.schemaId << "\n";
      return 2;
    }
    doc.specifications.swap(kept);
  }
  Evaluator ev(model, doc, maxFailures);
  Evaluator::Result res = ev.run();
  auto t1 = std::chrono::steady_clock::now();
  double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
  std::string err;
  if (!jsonOut.empty() && !writeFile(jsonOut, makeJson(pos[0], pos[1], model, doc, res, ms), err)) {
    std::cerr << "error: " << err << "\n"; return 2;
  }
  if (!htmlOut.empty() && !writeFile(htmlOut, makeHtml(pos[0], pos[1], model, doc, res, ms), err)) {
    std::cerr << "error: " << err << "\n"; return 2;
  }
  if (!sarifOut.empty() && !writeFile(sarifOut, makeSarif(pos[0], pos[1], model, doc, res), err)) {
    std::cerr << "error: " << err << "\n"; return 2;
  }
  if (!quiet) {
    std::cout << "IDS-Bolt " << kVersion << " | " << model.schemaId << " | " << model.countEntities() << " entities | "
              << (res.specs.size() - res.failedCount) << "/" << res.specs.size() << " specifications passed | "
              << std::fixed << std::setprecision(1) << ms << " ms\n";
    for (size_t i = 0; i < res.specs.size(); ++i) {
      const auto& s = res.specs[i];
      std::cout << (s.passed ? "  PASS  " : "  FAIL  ") << (s.name.empty() ? "(unnamed)" : s.name)
                << "  [applicable=" << s.applicable << ", failed=" << s.failed << "]\n";
      for (const auto& f : s.failures) {
        std::cout << "          - " << f.message;
        if (!f.guid.empty()) std::cout << " [GlobalId=" << f.guid << "]";
        std::cout << "\n";
      }
    }
    if (res.totalFailures > res.returnedFailures) {
      std::cout << "Failures returned: " << res.returnedFailures << "/" << res.totalFailures
                << " (limit " << res.failureLimit << "; use --max-failures 0 for all)\n";
    }
    std::cout << (res.passed ? "RESULT: PASS\n" : "RESULT: FAIL\n");
  }
  return res.passed ? 0 : 1;
}

int main(int argc, char** argv) {
#ifdef __wasi__
  return runMain(argc, argv);
#else
  try {
    return runMain(argc, argv);
  } catch (const std::bad_alloc&) {
    std::cerr << "error: out of memory\n";
    return 2;
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 2;
  } catch (...) {
    std::cerr << "error: unexpected internal failure\n";
    return 2;
  }
#endif
}
