
#include <gba.h>
#include <gba_video.h>
#include <gba_input.h>
#include <gba_systemcalls.h>
#include <gba_interrupt.h>
#include <stdlib.h>
#include <math.h>

// GBA Mode 3 double buffering
// Mode 3: only one framebuffer, always draw to VRAM after VBlank
// Software backbuffer in RAM to avoid flicker
#define VRAM_PTR ((u16*)0x06000000)
#define FRAMEBUFFER_SIZE (240*160)
#include <string.h>

u16 backbuffer[FRAMEBUFFER_SIZE] __attribute__((section(".sbss")));

#define SCREEN_WIDTH 240
#define SCREEN_HEIGHT 160
#define MAX_PEGS 20
#define NUM_PEGS 10
#define BALL_RADIUS 5
#define PEG_RADIUS 4
#define MAX_LIVES 5

typedef struct {
    int x, y;
    bool alive;
} Peg;

typedef struct {
    float x, y;
    float vx, vy;
    bool active;
} Ball;

u16* fb = backbuffer;
Peg pegs[MAX_PEGS];
Ball ball;
int lives = MAX_LIVES;
int aim_angle = 90; // degrees, 0=right, 180=left
int aim_min = 10;
int aim_max = 170;
int force = 0;
bool charging = false;
bool game_over = false;
bool win = false;

u16 RGB15(int r, int g, int b) { return (r)|((g)<<5)|((b)<<10); }

void plot_pixel(int x, int y, u16 color) {
    if (x >= 0 && x < SCREEN_WIDTH && y >= 0 && y < SCREEN_HEIGHT)
        fb[y * SCREEN_WIDTH + x] = color;
}

void fill_screen(u16 color) {
    for (int i = 0; i < FRAMEBUFFER_SIZE; i++)
        fb[i] = color;
}

void draw_circle(int cx, int cy, int r, u16 color) {
    for (int y = -r; y <= r; y++) {
        for (int x = -r; x <= r; x++) {
            if (x*x + y*y <= r*r)
                plot_pixel(cx + x, cy + y, color);
        }
    }
}

void draw_line(int x0, int y0, int x1, int y1, u16 color) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, e2;
    while (1) {
        plot_pixel(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void draw_text(int x, int y, const char* str, u16 color) {
    // Placeholder: implement if you have a font system
}

void draw_number(int x, int y, int num, u16 color) {
    // Placeholder: implement if you have a font system
}

int rand_range(int min, int max) {
    return min + rand() % (max - min + 1);
}

void reset_pegs() {
    for (int i = 0; i < NUM_PEGS; i++) {
        pegs[i].x = rand_range(30, SCREEN_WIDTH - 30);
        pegs[i].y = rand_range(30, SCREEN_HEIGHT - 30);
        pegs[i].alive = true;
    }
}

void reset_ball() {
    ball.x = SCREEN_WIDTH / 2;
    ball.y = SCREEN_HEIGHT - BALL_RADIUS - 2; // Launch from bottom, fully visible
    ball.vx = 0;
    ball.vy = 0;
    ball.active = false;
}

void draw() {
    fill_screen(RGB15(0,0,0));
    for (int i = 0; i < NUM_PEGS; i++) {
        if (pegs[i].alive) {
            draw_circle(pegs[i].x, pegs[i].y, PEG_RADIUS, RGB15(0,31,0));
        }
    }
    // Draw ball
    if (ball.active || !game_over) {
        draw_circle((int)ball.x, (int)ball.y, BALL_RADIUS, RGB15(31,31,31));
    }
    // Draw aim line and force bar if aiming (not active and not game over)
    if (!ball.active && !game_over) {
        int len = 20 + force / 2;
        float rad = aim_angle * 3.14159f / 180.0f;
        int ax = (int)(ball.x + len * cosf(rad));
        int ay = (int)(ball.y - len * sinf(rad));
        draw_line((int)ball.x, (int)ball.y, ax, ay, RGB15(31,0,0));
        // Draw force bar (indicator)
        int bar_x = SCREEN_WIDTH - 30;
        int bar_y = SCREEN_HEIGHT - 30;
        int bar_h = 20;
        int bar_w = 8;
        // Draw bar background
        for (int y = 0; y < bar_h; y++) {
            for (int x = 0; x < bar_w; x++) {
                plot_pixel(bar_x + x, bar_y + y, RGB15(8,8,8));
            }
        }
        // Draw filled force
        int filled = (force * bar_h) / 100;
        for (int y = bar_h - filled; y < bar_h; y++) {
            for (int x = 0; x < bar_w; x++) {
                plot_pixel(bar_x + x, bar_y + y, RGB15(31,8,0));
            }
        }
    }
    draw_number(50, 5, lives, RGB15(31,31,31));
    if (game_over) {
        draw_text(80, 70, win ? "YOU WIN!" : "GAME OVER", RGB15(31,31,31));
    }
}

void fire_ball() {
    float rad = aim_angle * 3.14159f / 180.0f;
    float speed = 2.0f + (force / 10.0f);
    ball.vx = speed * cosf(rad);
    ball.vy = -speed * sinf(rad);
    ball.active = true;
}

void update_ball() {
    if (!ball.active) return;
    ball.x += ball.vx;
    ball.y += ball.vy;
    // Gravity
    ball.vy += 0.1f;
    // Collide with pegs
    for (int i = 0; i < NUM_PEGS; i++) {
        if (pegs[i].alive) {
            float dx = ball.x - pegs[i].x;
            float dy = ball.y - pegs[i].y;
            float dist = sqrtf(dx*dx + dy*dy);
            if (dist < BALL_RADIUS + PEG_RADIUS) {
                pegs[i].alive = false;
                ball.vx *= 0.7f;
                ball.vy *= -0.7f;
            }
        }
    }
    // Collide with walls
    if (ball.x < BALL_RADIUS) { ball.x = BALL_RADIUS; ball.vx *= -1; }
    if (ball.x > SCREEN_WIDTH - BALL_RADIUS) { ball.x = SCREEN_WIDTH - BALL_RADIUS; ball.vx *= -1; }
    if (ball.y < BALL_RADIUS) { ball.y = BALL_RADIUS; ball.vy *= -1; }
    // Out of bounds
    if (ball.y > SCREEN_HEIGHT) {
        ball.active = false;
        lives--;
        if (lives <= 0) {
            game_over = true;
            win = false;
        }
    }
}

void check_win() {
    int left = 0;
    for (int i = 0; i < NUM_PEGS; i++) {
        if (pegs[i].alive) left++;
    }
    if (left == 0) {
        game_over = true;
        win = true;
    }
}

int main() {
    irqInit();
    irqEnable(IRQ_VBLANK);
    REG_DISPCNT = MODE_3 | BG2_ON;
    srand(42);
    reset_pegs();
    reset_ball();
    REG_DISPCNT = MODE_3 | BG2_ON;
    while (1) {
        VBlankIntrWait(); // Wait for VBlank before drawing
        scanKeys();
        u16 keys = keysHeld();
        if (!game_over) {
            if (!ball.active) {
                // Allow full 10-170 degree aim when at top, restrict more if lower
                int min_angle = aim_min;
                int max_angle = aim_max;
                if (ball.y > SCREEN_HEIGHT / 2) {
                    min_angle = 30;
                    max_angle = 150;
                }
                if (keys & KEY_LEFT)  aim_angle += 2;
                if (keys & KEY_RIGHT) aim_angle -= 2;
                if (aim_angle < min_angle) aim_angle = min_angle;
                if (aim_angle > max_angle) aim_angle = max_angle;
                if (keys & KEY_A) {
                    charging = true;
                    force += 1;
                    if (force > 100) force = 100;
                } else if (charging) {
                    fire_ball();
                    charging = false;
                    force = 0;
                }
            }
            update_ball();
            // Clamp ball position to always be fully on screen
            if (ball.x < BALL_RADIUS) ball.x = BALL_RADIUS;
            if (ball.x > SCREEN_WIDTH - BALL_RADIUS) ball.x = SCREEN_WIDTH - BALL_RADIUS;
            if (ball.y < BALL_RADIUS) ball.y = BALL_RADIUS;
            if (ball.y > SCREEN_HEIGHT - BALL_RADIUS) ball.y = SCREEN_HEIGHT - BALL_RADIUS;
            check_win();
        } else {
            if (keys & KEY_START) {
                game_over = false;
                win = false;
                lives = MAX_LIVES;
                reset_pegs();
                reset_ball();
                aim_angle = 90;
                force = 0;
            }
        }
        draw();
        // Copy backbuffer to VRAM in one go
        memcpy(VRAM_PTR, backbuffer, FRAMEBUFFER_SIZE * sizeof(u16));
    }
    return 0;
}
