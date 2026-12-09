// b64-bench-compare <baseline.kv> <candidate.kv> <thresholds.kv> <out.json> <out.csv>
// Inputs are flat "metric=value" files produced by scripts/benchmark.sh.
// Thresholds: "metric=max_regression_pct" (or "metric=max_abs" with suffix _abs).
// Exit 0 = ACCEPT, 1 = REJECT, 2 = input error. Offline; writes local files only.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

namespace {
using Kv = std::map<std::string, std::string>;
bool load(const char* path, Kv& out) {
  FILE* f = std::fopen(path, "re");
  if (!f) return false;
  char line[512];
  while (std::fgets(line, sizeof(line), f)) {
    char* eq = std::strchr(line, '=');
    if (!eq || line[0] == '#') continue;
    *eq = 0;
    std::string v(eq + 1);
    while (!v.empty() && (v.back() == '\n' || v.back() == '\r')) v.pop_back();
    out[line] = v;
  }
  std::fclose(f);
  return true;
}
std::string get(const Kv& m, const char* k) { auto it = m.find(k); return it == m.end() ? "" : it->second; }
}  // namespace

int main(int argc, char** argv) {
  if (argc != 6) { std::fprintf(stderr, "usage: b64-bench-compare base cand thresholds out.json out.csv\n"); return 2; }
  Kv base, cand, thr;
  if (!load(argv[1], base) || !load(argv[2], cand) || !load(argv[3], thr)) return 2;
  FILE* csv = std::fopen(argv[5], "we");
  FILE* js = std::fopen(argv[4], "we");
  if (!csv || !js) return 2;
  std::fprintf(csv, "metric,baseline,candidate,delta_pct,limit,status\n");
  bool ok = true;
  std::string metrics;
  for (const auto& [k, lim] : thr) {
    const std::string bv = get(base, k.c_str()), cv = get(cand, k.c_str());
    const char* status = "PASS";
    double d = 0;
    if (bv.empty() || cv.empty()) { status = "MISSING"; ok = false; }
    else {
      const double b = std::strtod(bv.c_str(), nullptr), c = std::strtod(cv.c_str(), nullptr);
      const double L = std::strtod(lim.c_str(), nullptr);
      d = b != 0 ? (c - b) / b * 100.0 : (c == 0 ? 0 : 100.0);
      if (d > L) { status = "FAIL"; ok = false; }
    }
    std::fprintf(csv, "%s,%s,%s,%.2f,%s,%s\n", k.c_str(), bv.c_str(), cv.c_str(), d, lim.c_str(), status);
    char buf[256];
    std::snprintf(buf, sizeof(buf), "%s\"%s\":{\"baseline\":\"%s\",\"candidate\":\"%s\",\"delta_pct\":%.2f,\"status\":\"%s\"}",
                  metrics.empty() ? "" : ",", k.c_str(), bv.c_str(), cv.c_str(), d, status);
    metrics += buf;
  }
  auto s = [&](const Kv& m, const char* k) { return get(m, k); };
  std::fprintf(js,
    "{\n  \"baseline_kernel\": \"%s\",\n  \"candidate_kernel\": \"%s\",\n"
    "  \"source_sha256\": \"%s\",\n  \"kernel_sha256\": \"%s\",\n  \"rootfs_sha256\": \"%s\",\n"
    "  \"compiler_version\": \"%s\",\n  \"metrics\": {%s},\n"
    "  \"sanitizers\": \"%s\",\n  \"abi_tests\": \"%s\",\n  \"determinism\": \"%s\",\n"
    "  \"acceptance\": \"%s\"\n}\n",
    s(base, "kernel_version").c_str(), s(cand, "kernel_version").c_str(),
    s(cand, "source_sha256").c_str(), s(cand, "kernel_sha256").c_str(), s(cand, "rootfs_sha256").c_str(),
    s(cand, "compiler_version").c_str(), metrics.c_str(),
    s(cand, "sanitizers").empty() ? "NOT_RUN" : s(cand, "sanitizers").c_str(),
    s(cand, "abi_tests").empty() ? "NOT_RUN" : s(cand, "abi_tests").c_str(),
    s(cand, "determinism").empty() ? "NOT_RUN" : s(cand, "determinism").c_str(),
    ok ? "ACCEPT" : "REJECT");
  std::fclose(csv); std::fclose(js);
  return ok ? 0 : 1;
}
