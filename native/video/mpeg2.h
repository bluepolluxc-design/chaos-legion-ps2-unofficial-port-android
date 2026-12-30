// Small wrapper around the MPEG-2 decoder Android itself used (upstream/libmpeg2, Apache 2.0).
#pragma once
#include <cstdint>
#include <vector>
class Mpeg2 {
 public:
  Mpeg2() = default; ~Mpeg2(); Mpeg2(const Mpeg2&) = delete; Mpeg2& operator=(const Mpeg2&) = delete;
  bool open(int width, int height);
  // One coded picture (with any headers before it). True when a picture is ready in display order: NV12, width x height.
  bool decode(const uint8_t* p, size_t n, std::vector<uint8_t>& nv12);
  bool flush(std::vector<uint8_t>& nv12);  // the pictures still held back at the end
  int width = 0, height = 0, errors = 0;
 private:
  bool call(const uint8_t* p, size_t n, size_t* used, std::vector<uint8_t>& nv12, int* code);
  bool params(bool header_only);
  void* obj_ = nullptr; std::vector<void*> mem_; std::vector<uint8_t> buf_; bool header_ = false, flushing_ = false;
};
