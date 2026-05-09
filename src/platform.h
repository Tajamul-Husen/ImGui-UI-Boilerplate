#ifndef PLATFORM_H
#define PLATFORM_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>


#ifdef DEBUG
#include <stdio.h>
#define DEBUG_LOG(msg, ...) do { char buffer[512]; snprintf(buffer, sizeof(buffer), msg, ##__VA_ARGS__); OutputDebugStringA(buffer); } while(0)
#define ASSERT(expr) do { if(!expr) { __debugbreak(); } } while(0)                  
#else
#define DEBUG_LOG(msg, ...)
#define ASSERT(expr) (void)(expr)
#endif

enum KeyCode
{
  BACKSPACE = 0x08,
  TAB = 0x09,
  ENTER = 0x0D,
  ESCAPE = 0x1B,
  SPACE = 0x20,

  LEFT = 0x25,
  UP = 0x26,
  RIGHT = 0x27,
  DOWN = 0x28,

  D0 = 0x30,
  D1 = 0x31,
  D2 = 0x32,
  D3 = 0x33,
  D4 = 0x34,
  D5 = 0x35,
  D6 = 0x36,
  D7 = 0x37,
  D8 = 0x38,
  D9 = 0x39,

  A = 0x41,
  B = 0x42,
  C = 0x43,
  D = 0x44,
  E = 0x45,
  F = 0x46,
  G = 0x47,
  H = 0x48,
  I = 0x49,
  J = 0x4A,
  K = 0x4B,
  L = 0x4C,
  M = 0x4D,
  N = 0x4E,
  O = 0x4F,
  P = 0x50,
  Q = 0x51,
  R = 0x52,
  S = 0x53,
  T = 0x54,
  U = 0x55,
  V = 0x56,
  W = 0x57,
  X = 0x58,
  Y = 0x59,
  Z = 0x5A,

  LSHIFT = 0xA0,
  RSHIFT = 0xA1,
  LCONTROL = 0xA2,
  RCONTROL = 0xA3,
  LALT = 0xA4,
  RALT = 0xA5,
};

enum MouseCode
{
  Left = 0,
  Middle = 1,
  Right = 2,
  Last = 3,
};

enum EventType
{
  WINDOW_RESIZE_EVENT,
  KEY_PRESSED_EVENT,
  KEY_RELEASED_EVENT,
  MOUSE_MOVED_EVENT,
  MOUSE_SCROLL_EVENT,
  MOUSE_BTN_PRESSED_EVENT,
  MOUSE_BTN_RELEASED_EVENT,
};

struct Event
{
  EventType type;
  union
  {
    struct
    {
      int width;
      int height;
    } window_resize_event;
    struct
    {
      float x_pos;
      float y_pos;
      float prev_x_pos;
      float prev_y_pos;
    } mouse_move_event;
    struct
    {
      float y_offset;
    } mouse_scroll_event;
    struct
    {
      unsigned int key_code;
      unsigned int key_repeat;
    } key_press_event;
    struct
    {
      unsigned int mouse_code;
    } mouse_btn_press_event;
  } data;
};

struct MousePosition
{
  float x, y;
};

struct Buffer
{
  char *data = NULL;
  size_t size = 0;
};

struct PlatformInit
{
  int width;
  int height;
  const char *title;
  void (*on_init)(void) = NULL;
  void (*on_render)(void) = NULL;
  void (*on_event)(Event *) = NULL;
  void (*on_cleanup)(void) = NULL;
};

struct Texture
{
  ImTextureID id = NULL;
  int width;
  int height;
};

void platform_init(PlatformInit *platform_init_data);
void platform_run();
void platform_open_file_dialog(char* filepath, size_t size);
void platform_read_file(Buffer *file_buffer, const char *filepath);
void platform_load_texture(Texture *texture, const char *filepath);
void platform_release_texture(Texture *texture);
bool platform_key_up(KeyCode code);
bool platform_key_down(KeyCode code);
bool platform_mouse_btn_up(MouseCode code);
bool platform_mouse_btn_down(MouseCode code);
void platform_get_mouse_pos(MousePosition *mouse_pos);
void platform_get_prev_mouse_pos(MousePosition *mouse_pos);
HWND platform_get_window_handle();
void platform_get_window_size(int *width, int *height);
void platform_shutdown();

#endif /* PLATFORM_H */