
#include <furi.h>
#include <furi_hal.h>
#include <gui/gui.h>
#include <gui/view_port.h>
#include <input/input.h>
#include <storage/storage.h>
#include <stdio.h>
#include <string.h>

#define NOTE_PATH "/ext/apps_data/flipdecc_note.txt"

typedef enum {
    MENU,
    WIFI,
    BATTERY,
    STORAGE,
    NOTES,
    REMINDER,
    ALERT
} Screen;

typedef struct {
    uint8_t selected;
    Screen screen;
    FuriMessageQueue* queue;
    char note[64];
    uint8_t cursor;
    uint8_t letter;
    uint16_t minutes;
    uint16_t seconds;
    uint8_t ticks;
    bool timer_running;
} App;

static const char* items[] = {
    "Check WiFi", "Battery", "Storage", "Notes", "Reminders"
};

static const char letters[] =
    " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.,!?";

static void draw(Canvas* c, void* context) {
    App* a = context;
    char line[40];

    canvas_clear(c);
    canvas_set_font(c, FontPrimary);

    if(a->screen == MENU) {
        canvas_draw_str(c, 5, 11, "FlipDECC");
        canvas_set_font(c, FontSecondary);

        for(uint8_t i = 0; i < 5; i++) {
            uint8_t y = 24 + i * 9;
            if(i == a->selected) {
                canvas_draw_box(c, 2, y - 8, 124, 10);
                canvas_set_color(c, ColorWhite);
            }
            canvas_draw_str(c, 7, y, items[i]);
            canvas_set_color(c, ColorBlack);
        }
        return;
    }

    canvas_set_font(c, FontSecondary);

    if(a->screen == WIFI) {
        canvas_draw_str(c, 5, 12, "WIFI CHECK");
        canvas_draw_str(c, 5, 30, "Built-in WiFi: NO");
        canvas_draw_str(c, 5, 43, "External module needed");
    }

    else if(a->screen == BATTERY) {
        canvas_draw_str(c, 5, 12, "BATTERY");
        snprintf(line, sizeof(line), "Charge: %u%%",
                 furi_hal_power_get_pct());
        canvas_draw_str(c, 5, 30, line);
        canvas_draw_str(c, 5, 45,
            furi_hal_power_is_charging() ? "Charging" : "Not charging");
    }

    else if(a->screen == STORAGE) {
        uint64_t total = 0, free_space = 0;
        Storage* s = furi_record_open(RECORD_STORAGE);

        FS_Error error = storage_common_fs_info(
            s, "/ext", &total, &free_space);

        furi_record_close(RECORD_STORAGE);

        canvas_draw_str(c, 5, 12, "SD STORAGE");

        if(error == FSE_OK) {
            snprintf(line, sizeof(line), "Total: %llu MB",
                (unsigned long long)(total / 1048576));
            canvas_draw_str(c, 5, 28, line);

            snprintf(line, sizeof(line), "Free: %llu MB",
                (unsigned long long)(free_space / 1048576));
            canvas_draw_str(c, 5, 42, line);

            snprintf(line, sizeof(line), "Used: %llu MB",
                (unsigned long long)((total-free_space) / 1048576));
            canvas_draw_str(c, 5, 56, line);
        } else {
            canvas_draw_str(c, 5, 35, "SD unavailable");
        }
    }

    else if(a->screen == NOTES) {
        canvas_draw_str(c, 5, 12, "NOTES");
        canvas_draw_str(c, 5, 27, a->note);
        canvas_draw_str(c, 5, 43, "UP/DOWN: Letter");
        canvas_draw_str(c, 5, 54, "LEFT/RIGHT: Move");
        canvas_draw_str(c, 5, 63, "OK: Save");
    }

    else if(a->screen == REMINDER) {
        canvas_draw_str(c, 5, 12, "REMINDER");

        if(a->timer_running) {
            snprintf(line, sizeof(line), "Time: %02u:%02u",
                a->seconds / 60, a->seconds % 60);
            canvas_draw_str(c, 5, 35, line);
            canvas_draw_str(c, 5, 55, "BACK: Cancel");
        } else {
            snprintf(line, sizeof(line), "Minutes: %u", a->minutes);
            canvas_draw_str(c, 5, 30, line);
            canvas_draw_str(c, 5, 48, "UP/DOWN: Adjust");
            canvas_draw_str(c, 5, 60, "OK: Start");
        }
    }

    else if(a->screen == ALERT) {
        canvas_draw_str(c, 5, 20, "REMINDER!");
        canvas_draw_str(c, 5, 42, "TIME IS UP!");
        canvas_draw_str(c, 5, 60, "OK: Dismiss");
    }

    if(a->screen != ALERT)
        canvas_draw_str(c, 5, 63, "BACK: Menu");
}

static void input(InputEvent* event, void* context) {
    App* a = context;
    furi_message_queue_put(a->queue, event, 0);
}

static void save_note(App* a) {
    Storage* s = furi_record_open(RECORD_STORAGE);
    storage_simply_mkdir(s, "/ext/apps_data");

    File* f = storage_file_alloc(s);

    bool ok = storage_file_open(
        f, NOTE_PATH,
        FSAM_WRITE,
        FSOM_CREATE_ALWAYS
    );

    if(ok) {
        storage_file_write(f, a->note, strlen(a->note));
        storage_file_close(f);
    }

    storage_file_free(f);
    furi_record_close(RECORD_STORAGE);
}

static void load_note(App* a) {
    Storage* s = furi_record_open(RECORD_STORAGE);
    File* f = storage_file_alloc(s);

    memset(a->note, 0, sizeof(a->note));

    if(storage_file_open(
        f, NOTE_PATH, FSAM_READ, FSOM_OPEN_EXISTING)) {
        storage_file_read(f, a->note, sizeof(a->note) - 1);
        storage_file_close(f);
    }

    storage_file_free(f);
    furi_record_close(RECORD_STORAGE);
}

int32_t flipdecc_app(void* p) {
    UNUSED(p);

    App a = {0};
    a.queue = furi_message_queue_alloc(8, sizeof(InputEvent));
    a.screen = MENU;
    a.minutes = 1;

    Gui* gui = furi_record_open(RECORD_GUI);
    ViewPort* vp = view_port_alloc();

    view_port_draw_callback_set(vp, draw, &a);
    view_port_input_callback_set(vp, input, &a);
    gui_add_view_port(gui, vp, GuiLayerFullscreen);

    InputEvent e;
    bool running = true;

    while(running) {
        if(a.timer_running) {
            a.ticks++;
            if(a.ticks >= 10) {
                a.ticks = 0;
                if(a.seconds > 0) a.seconds--;
                if(a.seconds == 0) {
                    a.timer_running = false;
                    a.screen = ALERT;
                }
            }
        }

        if(furi_message_queue_get(a.queue, &e, 100) == FuriStatusOk &&
           e.type == InputTypePress) {

            if(e.key == InputKeyBack) {
                if(a.screen == MENU) running = false;
                else {
                    a.screen = MENU;
                    a.timer_running = false;
                }
            }

            else if(a.screen == MENU) {
                if(e.key == InputKeyUp && a.selected > 0) a.selected--;
                if(e.key == InputKeyDown && a.selected < 4) a.selected++;

                if(e.key == InputKeyOk) {
                    a.screen = (Screen)(a.selected + 1);
                    if(a.screen == NOTES) load_note(&a);
                }
            }

            else if(a.screen == NOTES) {
                if(e.key == InputKeyUp) {
                    a.letter = (a.letter + 1) % (sizeof(letters)-1);
                    a.note[a.cursor] = letters[a.letter];
                }
                if(e.key == InputKeyDown) {
                    a.letter = a.letter == 0 ?
                        (uint8_t)(sizeof(letters)-2) : (uint8_t)(a.letter-1);
                    a.note[a.cursor] = letters[a.letter];
                }
                if(e.key == InputKeyRight && a.cursor < 62) {
                    a.cursor++;
                    a.letter = 0;
                    a.note[a.cursor] = ' ';
                }
                if(e.key == InputKeyLeft && a.cursor > 0) a.cursor--;
                if(e.key == InputKeyOk) save_note(&a);
            }

            else if(a.screen == REMINDER && !a.timer_running) {
                if(e.key == InputKeyUp && a.minutes < 99) a.minutes++;
                if(e.key == InputKeyDown && a.minutes > 1) a.minutes--;
                if(e.key == InputKeyOk) {
                    a.seconds = a.minutes * 60;
                    a.timer_running = true;
                    a.ticks = 0;
                }
            }

            else if(a.screen == ALERT && e.key == InputKeyOk) {
                a.screen = MENU;
            }
        }

        view_port_update(vp);
    }

    gui_remove_view_port(gui, vp);
    view_port_free(vp);
    furi_message_queue_free(a.queue);
    furi_record_close(RECORD_GUI);

    return 0;
}

