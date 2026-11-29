/* Copyright 2026 FreeFlow Launchpad
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The one interface every FreeFlow core DLL exposes. Plain C, no C++ types and no Windows
 * headers, so a core can be swapped without the host knowing anything about it.
 *
 * Ownership rules:
 *  - the host owns the window; the swap chain lifetime is handed over by ff_core_init/ff_core_shutdown;
 *  - the host owns files: it passes absolute paths in, a core never browses;
 *  - a core never creates a window, a dialog, a menu or an updater;
 *  - only one core is active at a time, but create/destroy may repeat in one process.
 */

#ifndef FF_CORE_H
#define FF_CORE_H

#include <stddef.h>

/* Defined only while building a core, so the DLL exports exactly these entry points. */
#if defined(FF_CORE_BUILD)
#define FF_CORE_API __declspec(dllexport)
#else
#define FF_CORE_API
#endif

#ifdef __cplusplus
extern "C"
{
#endif

/* 2: settings carry a category, binding and action settings, the host-built in-game menu
 *    (ff_core_show_menu), and the install/font paths in ff_init_desc. */
#define FF_CORE_ABI_VERSION 2

  /* Return codes. */
  enum
  {
    FF_OK = 0,
    FF_ERROR = -1,
    FF_BUSY = -2,
    FF_UNSUPPORTED = -3,
    FF_BAD_ARGUMENT = -4,
  };

  /* One bit per console; a core advertises the consoles it serves. */
  enum
  {
    FF_CONSOLE_3DS = 1u << 0,
    FF_CONSOLE_GAMECUBE = 1u << 1,
    FF_CONSOLE_WII = 1u << 2,
    FF_CONSOLE_WIIU = 1u << 3,
    FF_CONSOLE_NES = 1u << 4,
    FF_CONSOLE_SNES = 1u << 5,
    FF_CONSOLE_GB = 1u << 6,
    FF_CONSOLE_GBC = 1u << 7,
    FF_CONSOLE_GBA = 1u << 8,
    FF_CONSOLE_NDS = 1u << 9,
    FF_CONSOLE_N64 = 1u << 10,
  };

  typedef enum ff_state
  {
    FF_STATE_IDLE = 0,
    FF_STATE_RUNNING = 1,
    FF_STATE_PAUSED = 2,
    FF_STATE_STOPPING = 3,
    FF_STATE_ERROR = 4,
  } ff_state;

  typedef enum ff_event_type
  {
    FF_EVENT_NONE = 0,
    FF_EVENT_READY = 1,    /* the game started; text is the path the host passed */
    FF_EVENT_TITLE = 2,    /* the running title changed, for example a game the Wii Menu started */
    FF_EVENT_ERROR = 3,    /* text is the message to show the user */
    FF_EVENT_FINISHED = 4, /* emulation ended; the host may call ff_core_shutdown */
    FF_EVENT_LOG = 5,      /* text is a diagnostic line */
  } ff_event_type;

  typedef struct ff_event
  {
    int type;
    char text[512];
  } ff_event;

  /* The host window, in pixels. window is the CoreWindow's IUnknown/ABI pointer. */
  typedef struct ff_surface
  {
    void* window;
    int width;
    int height;
    float scale;
  } ff_surface;

  typedef struct ff_init_desc
  {
    int abi_version;
    ff_surface surface;
    const char* user_directory; /* UTF-8, absolute. Created when missing. */
    const char* log_directory;  /* UTF-8, absolute, may be NULL. */
    const char* install_directory; /* UTF-8, the read-only package folder holding the cores. */
    const char* font_path;         /* UTF-8 TTF the in-game menu is drawn with; may be NULL. */
  } ff_init_desc;

  typedef struct ff_core_info
  {
    const char* id;
    const char* name;
    const char* version;
    unsigned consoles; /* bitmask of FF_CONSOLE_* */
  } ff_core_info;

  /* Buttons a host can send. A core may ignore any of them. */
  enum
  {
    FF_BUTTON_A = 1u << 0,
    FF_BUTTON_B = 1u << 1,
    FF_BUTTON_X = 1u << 2,
    FF_BUTTON_Y = 1u << 3,
    FF_BUTTON_DPAD_UP = 1u << 4,
    FF_BUTTON_DPAD_DOWN = 1u << 5,
    FF_BUTTON_DPAD_LEFT = 1u << 6,
    FF_BUTTON_DPAD_RIGHT = 1u << 7,
    FF_BUTTON_START = 1u << 8,
    FF_BUTTON_BACK = 1u << 9,
    FF_BUTTON_LEFT_SHOULDER = 1u << 10,
    FF_BUTTON_RIGHT_SHOULDER = 1u << 11,
    FF_BUTTON_LEFT_STICK = 1u << 12,
    FF_BUTTON_RIGHT_STICK = 1u << 13,
    FF_BUTTON_GUIDE = 1u << 14,
  };

  typedef struct ff_input
  {
    unsigned player;
    unsigned buttons;
    float left_x;
    float left_y;
    float right_x;
    float right_y;
    float left_trigger;
    float right_trigger;
  } ff_input;

  typedef enum ff_setting_type
  {
    FF_SETTING_BOOL = 1,
    FF_SETTING_INT = 2,
    FF_SETTING_STRING = 3,
    FF_SETTING_CHOICE = 4,
    /* A controller binding. The value is one FF binding token (see below), "" for unbound, or
     * any other text for a binding the core keeps but the host cannot name ("custom"). */
    FF_SETTING_BINDING = 5,
    /* A command, such as "restore default bindings". Setting any value runs it. */
    FF_SETTING_ACTION = 6,
  } ff_setting_type;

  /* Binding tokens name the host's Xbox controller inputs, so every core is configured the same
   * way: A B X Y LB RB LT RT LS RS VIEW MENU DPAD_UP DPAD_DOWN DPAD_LEFT DPAD_RIGHT
   * LS_UP LS_DOWN LS_LEFT LS_RIGHT RS_UP RS_DOWN RS_LEFT RS_RIGHT */

  typedef struct ff_setting_info
  {
    const char* key;
    const char* label;
    int type;            /* ff_setting_type */
    int requires_restart;
    const char* choices; /* '|' separated for FF_SETTING_CHOICE, otherwise "" */
    int minimum;         /* FF_SETTING_INT */
    int maximum;         /* FF_SETTING_INT */
    const char* category; /* the menu tab: "General", "Graphics", "Audio", "Controls", "Wii", ... */
    const char* group;    /* a heading inside the tab, may be "" */
  } ff_setting_info;

  /* The in-game menu. The host owns its contents and navigation; the core only draws it over the
   * game, because the core owns the swap chain while a game runs. */
  enum
  {
    FF_ROW_NORMAL = 0,
    FF_ROW_HEADER = 1,   /* a section heading, never selected */
    FF_ROW_DISABLED = 2, /* drawn dimmed */
    FF_ROW_DANGER = 4,   /* drawn in the warning colour, such as Quit */
  };

  typedef struct ff_menu_row
  {
    const char* label;
    const char* value; /* right-aligned, may be "" */
    int flags;
  } ff_menu_row;

  typedef struct ff_menu
  {
    const char* title;
    const char* subtitle;
    const char* const* tabs;
    int tab_count;
    int active_tab;
    const ff_menu_row* rows;
    int row_count;
    int selected;
    const char* hint;   /* the button legend at the bottom */
    const char* prompt; /* a modal message such as "Press a button for A", "" for none */
    const char* toast;  /* a short status line, "" for none */
  } ff_menu;

  typedef struct ff_core ff_core;

  /* Static description, valid for the lifetime of the module. */
  FF_CORE_API const ff_core_info* ff_core_get_info(void);
  FF_CORE_API unsigned ff_core_abi_version(void);

  FF_CORE_API ff_core* ff_core_create(void);
  FF_CORE_API void ff_core_destroy(ff_core* core);

  /* Prepares config, saves, controllers and the video surface. */
  FF_CORE_API int ff_core_init(ff_core* core, const ff_init_desc* desc);
  /* Releases everything init created. Returns FF_BUSY while a game is still stopping. */
  FF_CORE_API int ff_core_shutdown(ff_core* core);

  /* Starts a game. console is one FF_CONSOLE_* value. */
  FF_CORE_API int ff_core_load(ff_core* core, const char* path, int console);

  /* Called once per host frame while a game is loaded. */
  FF_CORE_API int ff_core_run(ff_core* core);

  FF_CORE_API int ff_core_pause(ff_core* core);
  FF_CORE_API int ff_core_resume(ff_core* core);
  FF_CORE_API int ff_core_stop(ff_core* core);

  FF_CORE_API int ff_core_get_state(ff_core* core);

  /* The host window changed size, in pixels. */
  FF_CORE_API int ff_core_resize(ff_core* core, int width, int height, float scale);

  /* Controller state for one player; call every frame. */
  FF_CORE_API int ff_core_set_input(ff_core* core, const ff_input* input);

  FF_CORE_API int ff_core_save_state(ff_core* core, const char* path);
  FF_CORE_API int ff_core_load_state(ff_core* core, const char* path);

  /* Pops one pending event. Returns FF_OK when an event was written, FF_ERROR when empty. */
  FF_CORE_API int ff_core_poll_event(ff_core* core, ff_event* out);

  FF_CORE_API unsigned ff_core_setting_count(ff_core* core);
  FF_CORE_API int ff_core_setting_at(ff_core* core, unsigned index, ff_setting_info* out);
  FF_CORE_API int ff_core_get_setting(ff_core* core, const char* key, char* out, int capacity);
  FF_CORE_API int ff_core_set_setting(ff_core* core, const char* key, const char* value);

  /* Shows, updates or (menu == NULL) hides the in-game menu. The core copies everything it needs
   * before returning. While a menu is shown the core keeps presenting even when paused, and keeps
   * controller input away from the game. */
  FF_CORE_API int ff_core_show_menu(ff_core* core, const ff_menu* menu);

  /* Message for the last failure. Never NULL; valid until the next call. */
  FF_CORE_API const char* ff_core_last_error(ff_core* core);

#ifdef __cplusplus
}
#endif

#endif /* FF_CORE_H */
