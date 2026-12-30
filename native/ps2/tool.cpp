// Host tool: convert one sample (model|stage) or a whole disc.
#include "convert.h"
#include <cstdio>
#include <cstring>
#include <exception>
#include <fstream>
#include <iterator>
using namespace ps2;
int main(int c, char** v) {
  if (c < 4) { fprintf(stderr, "use: %s model|stage|disc IN OUT\n", v[0]); return 2; }
  try {
    if (!strcmp(v[1], "disc")) {
      const Report r = convert_disc(v[2], v[3], nullptr);
      printf("written %d, failed %d, not on disc %d, triangles %u, unread bytes %u\n%s", r.written, r.failed, r.skipped, r.mesh.triangles, r.mesh.unread_bytes, r.log.c_str());
      return r.failed != 0;
    }
    std::ifstream f(v[2], std::ios::binary); Bytes in((std::istreambuf_iterator<char>(f)), {});
    MeshStats s; const Bytes o = !strcmp(v[1], "stage") ? convert_stage(in, &s) : convert_model(in, &s);
    std::ofstream(v[3], std::ios::binary).write(reinterpret_cast<const char*>(o.data()), o.size());
    printf("%s: %zu -> %zu bytes, pieces %u strips %u triangles %u vertices %u unread %u\n", v[2], in.size(), o.size(), s.pieces, s.strips, s.triangles, s.vertices, s.unread_bytes);
  } catch (const std::exception& e) { printf("%s: FAILED: %s\n", v[2], e.what()); return 1; }
}
