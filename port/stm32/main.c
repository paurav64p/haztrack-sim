#include "app.h"
void board_init(void);

int main(void) {
    board_init();
    app_init();
    for (;;) {
        app_step();
    }
}
