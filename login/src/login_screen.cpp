#include "login_screen.hpp"
#include "../../compositor/src/surface.hpp"
#include "../../input/src/input.hpp"
#include "../../../zanop-kernel/src/auth/auth.hpp"
#include "../../../zanop-kernel/src/drivers/vga.hpp"

namespace {

constexpr std::size_t FIELD_CAP = 128;
constexpr std::size_t ERROR_CAP = 96;
constexpr std::size_t USERNAME_MAX = 31;
constexpr std::size_t PASSWORD_MIN = 8;

constexpr std::uint8_t SC_ESC = 0x01;

bool g_relogin_requested = false;

struct Form {
    char text[3][FIELD_CAP];
    std::size_t length[3];
    int active;
    int role;
    bool no_password;     // create the account without a password (Tab toggles it)
};

struct EditResult {
    bool submitted;
    bool cancelled;
};

std::size_t text_length(const char* text) {
    std::size_t length = 0;
    while (text[length] != '\0') ++length;
    return length;
}

bool text_equal(const char* left, const char* right) {
    std::size_t index = 0;
    while (left[index] != '\0' && left[index] == right[index]) ++index;
    return left[index] == right[index];
}

void text_copy(char* out, const char* in, std::size_t capacity) {
    if (capacity == 0) return;
    std::size_t index = 0;
    while (index + 1 < capacity && in[index] != '\0') {
        out[index] = in[index];
        ++index;
    }
    out[index] = '\0';
}

void append_text(char* out, std::size_t& length, std::size_t capacity, const char* text) {
    std::size_t index = 0;
    while (text[index] != '\0' && length + 1 < capacity) {
        out[length++] = text[index++];
    }
    out[length] = '\0';
}

bool allowed_name_char(char character) {
    return (character >= 'a' && character <= 'z') ||
           (character >= 'A' && character <= 'Z') ||
           (character >= '0' && character <= '9') ||
           character == '_' || character == '-';
}

bool valid_username(const char* name) {
    const std::size_t length = text_length(name);
    if (length == 0 || length > USERNAME_MAX) return false;
    for (std::size_t index = 0; index < length; ++index) {
        if (!allowed_name_char(name[index])) return false;
    }
    return true;
}

bool valid_password(const char* password) {
    const std::size_t length = text_length(password);
    return length >= PASSWORD_MIN && length <= FIELD_CAP - 1;
}

void form_reset(Form& form) {
    for (int field = 0; field < 3; ++field) {
        for (std::size_t index = 0; index < FIELD_CAP; ++index) form.text[field][index] = '\0';
        form.length[field] = 0;
    }
    form.active = 0;
    form.role = 1;
    form.no_password = false;
}

bool get_user_count(std::size_t& count) {
    return auth::user_count(&count);
}

const char* field_label(int field) {
    if (field == 0) return "USERNAME";
    if (field == 1) return "PASSWORD";
    return "CONFIRM PASSWORD";
}

const char* role_label(int role) {
    if (role == 2) return "ADMIN";
    if (role == 3) return "SUPERADMIN";
    return "USER";
}

users::Roles role_value(int role) {
    if (role == 2) return users::Roles::ADMIN;
    if (role == 3) return users::Roles::SUPERADMIN;
    return users::Roles::USER;
}

void field_value(const Form& form, int field, char* out, std::size_t capacity, bool mask) {
    if (capacity == 0) return;
    std::size_t length = form.length[field];
    if (length + 1 > capacity) length = capacity - 1;
    for (std::size_t index = 0; index < length; ++index) {
        out[index] = mask ? '*' : form.text[field][index];
    }
    out[length] = '\0';
}

void role_hint(int role_mask, char* out, std::size_t capacity) {
    if (capacity == 0) return;
    out[0] = '\0';
    std::size_t length = 0;
    append_text(out, length, capacity, "ROLE");
    if ((role_mask & 1) != 0) append_text(out, length, capacity, " 1=USER");
    if ((role_mask & 2) != 0) append_text(out, length, capacity, " 2=ADMIN");
    if ((role_mask & 4) != 0) append_text(out, length, capacity, " 3=SUPERADMIN");
}

void vga_puts(int row, int column, const char* text) {
    if (row < 0 || row >= static_cast<int>(VGA::HEIGHT) || column < 0) return;
    std::size_t out = static_cast<std::size_t>(column);
    std::size_t index = 0;
    while (text[index] != '\0' && out < VGA::WIDTH) {
        VGA::writer.put_at(out, static_cast<std::size_t>(row), text[index]);
        ++out;
        ++index;
    }
}

void draw_graphical(const char* title, const char* subtitle, const Form& form,
                    int text_fields, bool role_field, int role_mask, const char* error) {
    const std::size_t width = surface::pixel_width();
    const std::size_t height = surface::pixel_height();
    if (width == 0 || height == 0) return;

    surface::fill_pixel_rect(0, 0, width, height, {12, 24, 36});
    surface::fill_pixel_rect(0, 0, width, 6, {83, 220, 206});

    std::size_t margin = width / 6;
    std::size_t panel_width = width - margin * 2;
    if (panel_width > 620) panel_width = 620;
    const std::size_t panel_x = (width - panel_width) / 2;
    std::size_t panel_y = height / 7;
    std::size_t panel_height = height - panel_y * 2;
    if (panel_height < 250) {
        panel_y = height > 40 ? 20 : 0;
        panel_height = height > 40 ? height - 40 : height;
    }
    if (panel_y + panel_height > height) panel_height = height - panel_y;

    surface::fill_pixel_rect(panel_x + 5, panel_y + 6, panel_width, panel_height, {5, 12, 18});
    surface::fill_pixel_rect(panel_x, panel_y, panel_width, panel_height, {83, 220, 206});
    surface::fill_pixel_rect(panel_x + 2, panel_y + 2, panel_width - 4, panel_height - 4,
                             {12, 24, 36});

    surface::draw_text(panel_x + 28, panel_y + 22, title, {238, 245, 248}, 2);
    surface::draw_text(panel_x + 28, panel_y + 50, subtitle, {165, 184, 193}, 1);

    std::size_t y = panel_y + 82;
    for (int field = 0; field < text_fields; ++field) {
        const bool active = form.active == field;
        char value[48];
        field_value(form, field, value, sizeof(value), field > 0);
        if (field > 0 && form.no_password) {
            value[0] = '\0';
            const char* none = "(NO PASSWORD)";
            for (std::size_t i = 0; none[i] != '\0' && i + 1 < sizeof(value); ++i) { value[i] = none[i]; value[i + 1] = '\0'; }
        }
        surface::draw_text(panel_x + 28, y, field_label(field),
                           active ? surface::Color{83, 220, 206} : surface::Color{165, 184, 193}, 1);
        surface::fill_pixel_rect(panel_x + 28, y + 13, panel_width - 56, 24,
                                 active ? surface::Color{83, 220, 206} : surface::Color{50, 69, 78});
        surface::fill_pixel_rect(panel_x + 30, y + 15, panel_width - 60, 20, {7, 16, 25});
        const char* shown = active && value[0] == '\0' ? "_" : value;
        surface::draw_text(panel_x + 38, y + 19, shown, {238, 245, 248}, 1);
        y += 42;
    }
    if (text_fields == 3) {
        surface::draw_text(panel_x + 28, y, form.no_password ? "[X] NO PASSWORD   (TAB TO CHANGE)"
                                                              : "[ ] NO PASSWORD   (TAB TO CHANGE)",
                           form.no_password ? surface::Color{83, 220, 206} : surface::Color{165, 184, 193}, 1);
        y += 26;
    }

    if (role_field) {
        const bool active = form.active == text_fields;
        char hint[64];
        role_hint(role_mask, hint, sizeof(hint));
        surface::draw_text(panel_x + 28, y, hint,
                           active ? surface::Color{83, 220, 206} : surface::Color{165, 184, 193}, 1);
        surface::fill_pixel_rect(panel_x + 28, y + 13, panel_width - 56, 24,
                                 active ? surface::Color{83, 220, 206} : surface::Color{50, 69, 78});
        surface::fill_pixel_rect(panel_x + 30, y + 15, panel_width - 60, 20, {7, 16, 25});
        surface::draw_text(panel_x + 38, y + 19, role_label(form.role), {238, 245, 248}, 1);
    }

    if (error[0] != '\0') {
        surface::draw_text(panel_x + 28, panel_y + panel_height - 52, error, {240, 120, 120}, 1);
    }
    surface::draw_text(panel_x + 28, panel_y + panel_height - 26,
                       "ENTER=NEXT/SUBMIT   ESC=CANCEL   BACKSPACE=DELETE",
                       {165, 184, 193}, 1);
    surface::present();
}

void draw_text_mode(const char* title, const char* subtitle, const Form& form,
                    int text_fields, bool role_field, int role_mask, const char* error) {
    VGA::writer.clear_screen();
    vga_puts(1, 2, title);
    vga_puts(2, 2, subtitle);

    int row = 5;
    for (int field = 0; field < text_fields; ++field) {
        const bool active = form.active == field;
        char value[48];
        field_value(form, field, value, sizeof(value), field > 0);
        VGA::writer.put_at(0, static_cast<std::size_t>(row), active ? '>' : ' ');
        vga_puts(row, 2, field_label(field));
        vga_puts(row, 22, (field > 0 && form.no_password) ? "(NO PASSWORD)" : value);
        row += 2;
    }
    if (text_fields == 3) {
        vga_puts(row, 2, form.no_password ? "[X] NO PASSWORD (TAB TO CHANGE)" : "[ ] NO PASSWORD (TAB TO CHANGE)");
        row += 2;
    }

    if (role_field) {
        const bool active = form.active == text_fields;
        char hint[64];
        role_hint(role_mask, hint, sizeof(hint));
        VGA::writer.put_at(0, static_cast<std::size_t>(row), active ? '>' : ' ');
        vga_puts(row, 2, hint);
        vga_puts(row, 52, role_label(form.role));
    }

    if (error[0] != '\0') vga_puts(18, 2, error);
    vga_puts(21, 2, "ENTER=NEXT/SUBMIT   ESC=CANCEL   BACKSPACE=DELETE");
}

void draw_screen(const char* title, const char* subtitle, const Form& form,
                 int text_fields, bool role_field, int role_mask, const char* error) {
    if (surface::graphics_available()) {
        draw_graphical(title, subtitle, form, text_fields, role_field, role_mask, error);
    } else {
        draw_text_mode(title, subtitle, form, text_fields, role_field, role_mask, error);
    }
}

EditResult edit_fields(Form& form, int text_fields, bool role_field, int role_mask,
                       const char* title, const char* subtitle, char* error) {
    while (true) {
        draw_screen(title, subtitle, form, text_fields, role_field, role_mask, error);
        const std::uint8_t scancode = input::read_scancode();
        if (scancode == SC_ESC) return {false, true};
        const auto character = input::scancode_to_ascii(scancode);
        if (!character) continue;
        const char key = *character;

        if (key == '\b' || key == 127) {
            if (form.active < text_fields) {
                if (form.length[form.active] > 0) {
                    --form.length[form.active];
                    form.text[form.active][form.length[form.active]] = '\0';
                } else if (form.active > 0) {
                    --form.active;
                }
                error[0] = '\0';
            }
            continue;
        }

        if (key == '\t') {
            if (text_fields == 3) {                      // account creation forms only
                form.no_password = !form.no_password;
                if (form.no_password) {
                    for (int f = 1; f < 3; ++f) { form.length[f] = 0; form.text[f][0] = '\0'; }
                    if (form.active > 0 && form.active < text_fields) form.active = 0;
                }
                error[0] = '\0';
            }
            continue;
        }

        if (key == '\n' || key == '\r') {
            if (form.no_password && text_fields == 3 && form.active == 0) {
                if (role_field) { form.active = text_fields; error[0] = '\0'; continue; }
                return {true, false};
            }
            if (form.active < text_fields - 1) {
                ++form.active;
                error[0] = '\0';
                continue;
            }
            if (role_field && form.active < text_fields) {
                form.active = text_fields;
                error[0] = '\0';
                continue;
            }
            return {true, false};
        }

        if (key < 32 || key > 126) continue;

        if (form.active < text_fields) {
            char* buffer = form.text[form.active];
            std::size_t& length = form.length[form.active];
            if (form.active == 0) {
                if (length < USERNAME_MAX && allowed_name_char(key)) {
                    buffer[length++] = key;
                    buffer[length] = '\0';
                }
            } else if (length + 1 < FIELD_CAP) {
                buffer[length++] = key;
                buffer[length] = '\0';
            }
            error[0] = '\0';
        } else if (role_field) {
            const int selected = key - '0';
            if (selected >= 1 && selected <= 3) {
                const int bit = 1 << (selected - 1);
                if ((role_mask & bit) != 0) {
                    form.role = selected;
                    error[0] = '\0';
                } else {
                    text_copy(error, "ROLE NOT PERMITTED", ERROR_CAP);
                }
            }
        }
    }
}

void show_message(const char* title, const char* message) {
    while (true) {
        if (surface::graphics_available()) {
            const std::size_t width = surface::pixel_width();
            const std::size_t height = surface::pixel_height();
            surface::fill_pixel_rect(0, 0, width, height, {12, 24, 36});
            surface::fill_pixel_rect(0, 0, width, 6, {83, 220, 206});
            surface::draw_text(width / 8, height / 3, title, {238, 245, 248}, 2);
            surface::draw_text(width / 8, height / 3 + 40, message, {165, 184, 193}, 1);
            surface::draw_text(width / 8, height / 3 + 76, "PRESS ENTER OR ESC",
                               {83, 220, 206}, 1);
            surface::present();
        } else {
            VGA::writer.clear_screen();
            vga_puts(3, 4, title);
            vga_puts(5, 4, message);
            vga_puts(8, 4, "PRESS ENTER OR ESC");
        }

        const std::uint8_t scancode = input::read_scancode();
        if (scancode == SC_ESC) return;
        const auto character = input::scancode_to_ascii(scancode);
        if (character && (*character == '\n' || *character == '\r')) return;
    }
}

void login_account() {
    Form form;
    form_reset(form);
    char error[ERROR_CAP] = {};
    while (true) {
        const EditResult result = edit_fields(form, 2, false, 0, "SIGN IN",
                                              "NO PASSWORD ON THE ACCOUNT? LEAVE IT EMPTY", error);
        if (result.cancelled) {
            form_reset(form);
            error[0] = '\0';
            continue;
        }
        if (!valid_username(form.text[0])) {
            text_copy(error, "USERNAME: 1-31 LETTERS DIGITS _ -", ERROR_CAP);
            form.active = 0;
            continue;
        }
        if (auth::login(form.text[0], form.text[1])) return;     // an empty password works for accounts without one

        text_copy(error, "INVALID USERNAME OR PASSWORD", ERROR_CAP);
        form.length[1] = 0;
        form.text[1][0] = '\0';
        form.active = 1;
    }
}

}

namespace login_screen {

void run() {
    std::size_t count = 0;
    while (!get_user_count(count)) {
        show_message("SIGN IN", "ACCOUNT STORAGE ERROR");
    }
    if (count == 0) return;
    login_account();
}

void open_users() {
    const bool manage_users = auth::has(auth::Capability::ManageUsers);
    const bool manage_admins = auth::has(auth::Capability::ManageAdmins);
    if (!manage_users && !manage_admins) {
        show_message("SYSTEM > USERS", "ACCESS DENIED");
        return;
    }

    int role_mask = 0;
    if (manage_users) role_mask |= 1;
    if (manage_admins) role_mask |= 2 | 4;

    int default_role = 1;
    while (default_role < 3 && (role_mask & (1 << (default_role - 1))) == 0) ++default_role;

    Form form;
    form_reset(form);
    form.role = default_role;
    char error[ERROR_CAP] = {};
    while (true) {
        const EditResult result = edit_fields(form, 3, true, role_mask, "SYSTEM > USERS",
                                              "CREATE A USER ACCOUNT", error);
        if (result.cancelled) return;
        if (!valid_username(form.text[0])) {
            text_copy(error, "USERNAME: 1-31 LETTERS DIGITS _ -", ERROR_CAP);
            form.active = 0;
            continue;
        }
        if (!form.no_password && !valid_password(form.text[1])) {
            text_copy(error, "PASSWORD MUST BE 8-127 CHARACTERS", ERROR_CAP);
            form.active = 1;
            continue;
        }
        if (!form.no_password && !text_equal(form.text[1], form.text[2])) {
            text_copy(error, "PASSWORDS DO NOT MATCH", ERROR_CAP);
            form.length[2] = 0;
            form.text[2][0] = '\0';
            form.active = 2;
            continue;
        }
        if ((role_mask & (1 << (form.role - 1))) == 0) {
            text_copy(error, "ROLE NOT PERMITTED", ERROR_CAP);
            form.active = 3;
            continue;
        }

        const auto status = form.no_password
            ? auth::create_user_without_password(form.text[0], role_value(form.role))
            : auth::create_user(form.text[0], form.text[1], role_value(form.role));
        if (status == auth::Status::Ok) {
            show_message("SYSTEM > USERS", "USER CREATED");
            return;
        }

        text_copy(error, auth::status_text(status), ERROR_CAP);
        form.length[1] = 0;
        form.text[1][0] = '\0';
        form.length[2] = 0;
        form.text[2][0] = '\0';
        form.active = 1;
    }
}

void request_relogin() {
    g_relogin_requested = true;
}

bool relogin_requested() {
    return g_relogin_requested;
}

void clear_relogin_request() {
    g_relogin_requested = false;
}

}
