#pragma once
#include <GLES3/gl3.h>
#include <string>
#include <vector>
// Draws one converted stage with a camera that circles a point. All calls on the GL thread.
class StageView {
 public:
  void gl_lost() { *this = StageView(); }          // the old context and its objects are gone
  std::string load(const std::string& pac_path);   // returns an error text, or "" on success
  void resize(int w, int h) { w_ = w; h_ = h; }
  void turn(float dx, float dy);                   // fractions of the screen height
  void move(float dx, float dy);
  void zoom(float factor);
  void draw();
  int triangles() const { return triangles_; }
 private:
  struct Part { GLuint vao = 0, vbo = 0, ibo = 0; GLsizei count = 0; float at[3] = {}; };
  void drop();
  void add_parts(const std::vector<unsigned char>& pac, size_t mesh, const float at[3], std::vector<Part>& to, float lo[3], float hi[3]);
  GLuint program_ = 0, tex_[2] = {}; GLint u_mvp_ = -1, u_at_ = -1, u_lit_ = -1;
  std::vector<Part> tiles_, sky_;
  int w_ = 1, h_ = 1, triangles_ = 0;
  float center_[3] = {}, radius_ = 100, yaw_ = 0.7f, pitch_ = 0.6f, dist_ = 300;
};
