#pragma once

namespace login_screen {

void run();
void open_users();
void request_relogin();
bool relogin_requested();
void clear_relogin_request();

}
