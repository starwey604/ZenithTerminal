#pragma once
#include <memory>
#include <string>
union SDL_Event;
namespace zenith {
class Preview {
public:
    Preview(int width, int height);
    bool focused() const;
    void text_input(bool enabled);
    void title(const std::string& title);
    void set_relative(bool enabled);
    ~Preview();
    Preview(const Preview&) = delete;
    Preview& operator=(const Preview&) = delete;
    // Pointer event coordinates are in writeback image pixels, not window pixels.
    bool poll_event(SDL_Event& event);
    void set_source_size(int width, int height);
    void redraw();
    void show(const void* pixels, int pitch);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
