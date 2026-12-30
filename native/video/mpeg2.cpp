#include "mpeg2.h"
#include <cstdlib>
#include <cstring>
extern "C" {
#include "iv_datatypedef.h"
#include "iv.h"
#include "ivd.h"
#include "impeg2d.h"
}
namespace { IV_API_CALL_STATUS_T api(void* o, void* in, void* out) { return impeg2d_api_function(static_cast<iv_obj_t*>(o), in, out); } }

Mpeg2::~Mpeg2() {
  if (obj_) {  // lets its helper threads go
    std::vector<iv_mem_rec_t> rec(mem_.size()); for (auto& r : rec) r.u4_size = sizeof(iv_mem_rec_t);
    iv_retrieve_mem_rec_ip_t in{}; iv_retrieve_mem_rec_op_t out{}; in.u4_size = sizeof in; out.u4_size = sizeof out;
    in.e_cmd = IV_CMD_RETRIEVE_MEMREC; in.pv_mem_rec_location = rec.data(); api(obj_, &in, &out);
  }
  for (void* p : mem_) free(p);
}
bool Mpeg2::params(bool header_only) {
  ivd_ctl_set_config_ip_t in{}; ivd_ctl_set_config_op_t out{}; in.u4_size = sizeof in; out.u4_size = sizeof out;
  in.u4_disp_wd = 0; in.e_frm_skip_mode = IVD_SKIP_NONE; in.e_frm_out_mode = IVD_DISPLAY_FRAME_OUT;
  in.e_vid_dec_mode = header_only ? IVD_DECODE_HEADER : IVD_DECODE_FRAME; in.e_cmd = IVD_CMD_VIDEO_CTL; in.e_sub_cmd = IVD_CMD_CTL_SETPARAMS;
  return api(obj_, &in, &out) == IV_SUCCESS;
}
bool Mpeg2::open(int w, int h) {
  if (w < 16 || h < 16 || w > 1920 || h > 1088) return false;
  width = w; height = h; const UWORD32 mw = UWORD32(w + 15) & ~15u, mh = UWORD32(h + 31) & ~31u;
  iv_num_mem_rec_ip_t a{}; iv_num_mem_rec_op_t b{}; a.u4_size = sizeof a; b.u4_size = sizeof b; a.e_cmd = IV_CMD_GET_NUM_MEM_REC;
  if (api(nullptr, &a, &b) != IV_SUCCESS) return false;
  std::vector<iv_mem_rec_t> rec(b.u4_num_mem_rec); for (auto& r : rec) { memset(&r, 0, sizeof r); r.u4_size = sizeof r; }
  impeg2d_fill_mem_rec_ip_t f{}; impeg2d_fill_mem_rec_op_t g{};
  f.s_ivd_fill_mem_rec_ip_t.u4_size = sizeof f; g.s_ivd_fill_mem_rec_op_t.u4_size = sizeof g;
  f.s_ivd_fill_mem_rec_ip_t.e_cmd = IV_CMD_FILL_NUM_MEM_REC; f.s_ivd_fill_mem_rec_ip_t.pv_mem_rec_location = rec.data();
  f.s_ivd_fill_mem_rec_ip_t.u4_max_frm_wd = mw; f.s_ivd_fill_mem_rec_ip_t.u4_max_frm_ht = mh; f.e_output_format = IV_YUV_420SP_UV;
  if (api(nullptr, &f, &g) != IV_SUCCESS) return false;
  rec.resize(g.s_ivd_fill_mem_rec_op_t.u4_num_mem_rec_filled);
  for (auto& r : rec) {
    void* p = nullptr; const size_t al = r.u4_mem_alignment < 16 ? 16 : r.u4_mem_alignment;
    if (posix_memalign(&p, al, r.u4_mem_size + 64) != 0) return false;
    memset(p, 0, r.u4_mem_size + 64); r.pv_base = p; mem_.push_back(p);
  }
  impeg2d_init_ip_t i{}; impeg2d_init_op_t j{}; i.s_ivd_init_ip_t.u4_size = sizeof i; j.s_ivd_init_op_t.u4_size = sizeof j;
  i.s_ivd_init_ip_t.e_cmd = static_cast<decltype(i.s_ivd_init_ip_t.e_cmd)>(IV_CMD_INIT); i.s_ivd_init_ip_t.pv_mem_rec_location = rec.data(); i.s_ivd_init_ip_t.u4_num_mem_rec = UWORD32(rec.size());
  i.s_ivd_init_ip_t.u4_frm_max_wd = mw; i.s_ivd_init_ip_t.u4_frm_max_ht = mh; i.s_ivd_init_ip_t.e_output_format = IV_YUV_420SP_UV;
  iv_obj_t* o = static_cast<iv_obj_t*>(rec[0].pv_base); o->pv_fxns = reinterpret_cast<void*>(&impeg2d_api_function); o->u4_size = sizeof *o;
  if (api(o, &i, &j) != IV_SUCCESS) return false;
  obj_ = o;
  impeg2d_ctl_set_num_cores_ip_t c{}; impeg2d_ctl_set_num_cores_op_t d{}; c.u4_size = sizeof c; d.u4_size = sizeof d;
  c.e_cmd = IVD_CMD_VIDEO_CTL; c.e_sub_cmd = static_cast<IVD_CONTROL_API_COMMAND_TYPE_T>(IMPEG2D_CMD_CTL_SET_NUM_CORES); c.u4_num_cores = 1; api(obj_, &c, &d);
  buf_.resize(size_t(mw) * mh * 2);
  return params(true);
}
bool Mpeg2::call(const uint8_t* p, size_t n, size_t* used, std::vector<uint8_t>& nv12, int* code) {
  ivd_video_decode_ip_t in{}; ivd_video_decode_op_t out{}; in.u4_size = sizeof in; out.u4_size = sizeof out;
  const UWORD32 mw = UWORD32(width + 15) & ~15u, mh = UWORD32(height + 31) & ~31u;
  in.e_cmd = IVD_CMD_VIDEO_DECODE; in.pv_stream_buffer = const_cast<uint8_t*>(p); in.u4_num_Bytes = UWORD32(n);
  in.s_out_buffer.u4_num_bufs = 2; in.s_out_buffer.pu1_bufs[0] = buf_.data(); in.s_out_buffer.pu1_bufs[1] = buf_.data() + size_t(mw) * mh;
  in.s_out_buffer.u4_min_out_buf_size[0] = mw * mh; in.s_out_buffer.u4_min_out_buf_size[1] = mw * mh / 2;
  const bool ok = api(obj_, &in, &out) == IV_SUCCESS; *used = out.u4_num_bytes_consumed; *code = int(out.u4_error_code);
  if (!ok && !flushing_ && header_) ++errors;
  if (!out.u4_output_present) return false;
  const iv_yuv_buf_t& y = out.s_disp_frm_buf; if (!y.pv_y_buf || !y.pv_u_buf) return false;
  nv12.resize(size_t(width) * height * 3 / 2);
  for (int r = 0; r < height && r < int(y.u4_y_ht); ++r) memcpy(&nv12[size_t(r) * width], static_cast<const uint8_t*>(y.pv_y_buf) + size_t(r) * y.u4_y_strd, size_t(width) < y.u4_y_wd ? size_t(width) : y.u4_y_wd);
  for (int r = 0; r < height / 2 && r < int(y.u4_u_ht); ++r) memcpy(&nv12[size_t(height + r) * width], static_cast<const uint8_t*>(y.pv_u_buf) + size_t(r) * y.u4_u_strd, size_t(width));
  return true;
}
bool Mpeg2::decode(const uint8_t* p, size_t n, std::vector<uint8_t>& nv12) {
  size_t used = 0; int code = 0; bool got = false;
  if (!header_) { call(p, n, &used, nv12, &code); header_ = true; if (!params(false)) return false; }  // reads the size first, then the same bytes again
  for (int guard = 0; n > 4 && guard < 4; ++guard) {  // two rounds when the picture is stored as two fields
    got |= call(p, n, &used, nv12, &code); if (used == 0 || used >= n) break;
    p += used; n -= used;
    bool more = false; for (size_t i = 0; i + 3 < n; ++i) if (p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 1) { more = true; break; }
    if (!more) break;
  }
  return got;
}
bool Mpeg2::flush(std::vector<uint8_t>& nv12) {
  if (!obj_ || !header_) return false;
  if (!flushing_) {
    flushing_ = true; ivd_ctl_flush_ip_t in{}; ivd_ctl_flush_op_t out{}; in.u4_size = sizeof in; out.u4_size = sizeof out;
    in.e_cmd = IVD_CMD_VIDEO_CTL; in.e_sub_cmd = IVD_CMD_CTL_FLUSH; api(obj_, &in, &out);
  }
  static const uint8_t none[8] = {}; size_t used = 0; int code = 0; return call(none, 0, &used, nv12, &code);
}
