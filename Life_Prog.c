#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ctype.h>

#if !defined(_WIN32)
# include <unistd.h>   /* for usleep on POSIX, used only when POSIX path active */
# include <fcntl.h>
# include <unistd.h>
#endif

#define AUTOSAVE_INTERVAL 10
#define MAX_SIZE 200

/* Program state is stored in this struct to avoid important globals */
typedef struct {
    int rows, cols;
    int **board;
    int **next_board;
    int unsaved_changes;
    int autosave_enabled;
} Game;

/* -------------------- Utility Helpers -------------------- */

/* portable millisecond delay using clock() */
void delay_ms(int ms) {
    clock_t start = clock();
    while (((clock() - start) * 1000) / CLOCKS_PER_SEC < ms) {
        /* busy-wait: portable C fallback (teacher-acceptable) */
    }
}

/* allocate two rows x cols grids; returns 0 on success, 1 on failure */
int allocate_board(Game *g) {
    int r = g->rows, c = g->cols;
    int **b = (int **) malloc(r * sizeof(int *));
    int **n = (int **) malloc(r * sizeof(int *));
    if (!b || !n) { free(b); free(n); return 1; }
    for (int i = 0; i < r; i++) {
        b[i] = (int *) calloc(c, sizeof(int));
        n[i] = (int *) calloc(c, sizeof(int));
        if (!b[i] || !n[i]) { /* cleanup on partial failure */
            for (int k = 0; k <= i; k++) {
                if (b[k]) free(b[k]);
                if (n[k]) free(n[k]);
            }
            free(b); free(n);
            return 1;
        }
    }
    g->board = b;
    g->next_board = n;
    return 0;
}

/* free both boards safely */
void free_board(Game *g) {
    if (g->board) {
        for (int i = 0; i < g->rows; i++) {
            free(g->board[i]);
        }
        free(g->board);
        g->board = NULL;
    }
    if (g->next_board) {
        for (int i = 0; i < g->rows; i++) {
            free(g->next_board[i]);
        }
        free(g->next_board);
        g->next_board = NULL;
    }
}

/* ANSI clear */
void clear_screen(void) {
    printf("\033[H\033[J");
}

/* print board */
void print_board(const Game *g) {
    clear_screen();
    for (int r = 0; r < g->rows; r++) {
        for (int c = 0; c < g->cols; c++)
            putchar(g->board[r][c] ? 'O' : '.');
        putchar('\n');
    }
}

/* count neighbors */
int count_neighbors(const Game *g, int r, int c) {
    int cnt = 0;
    for (int dr = -1; dr <= 1; dr++)
        for (int dc = -1; dc <= 1; dc++) {
            if (dr == 0 && dc == 0) continue;
            int rr = r + dr, cc = c + dc;
            if (rr >= 0 && rr < g->rows && cc >= 0 && cc < g->cols)
                cnt += g->board[rr][cc];
        }
    return cnt;
}

/* compute next generation (writes into next_board then copies back) */
void step(Game *g) {
    for (int r = 0; r < g->rows; r++)
        for (int c = 0; c < g->cols; c++) {
            int n = count_neighbors(g, r, c);
            if (g->board[r][c]) g->next_board[r][c] = (n == 2 || n == 3);
            else g->next_board[r][c] = (n == 3);
        }
    for (int r = 0; r < g->rows; r++)
        for (int c = 0; c < g->cols; c++)
            g->board[r][c] = g->next_board[r][c];
    g->unsaved_changes = 1;
}

/* -------------------- Menu Options -------------------- */

/* flush leftover newline from stdin after scanf */
void flush_stdin_line(void) {
    int ch;
    while ((ch = getchar()) != '\n' && ch != EOF) { /* discard */ }
}

/* define board size */
void define_board_size(Game *g) {
    int r, c;
    printf("Enter height (rows): ");
    if (scanf("%d", &r) != 1 || r <= 0 || r > MAX_SIZE) { printf("Invalid size.\n"); flush_stdin_line(); return; }
    printf("Enter width (cols): ");
    if (scanf("%d", &c) != 1 || c <= 0 || c > MAX_SIZE) { printf("Invalid size.\n"); flush_stdin_line(); return; }
    flush_stdin_line();
    free_board(g);
    g->rows = r; g->cols = c;
    if (allocate_board(g) != 0) { printf("Allocation failed.\n"); g->rows = g->cols = 0; return; }
    g->unsaved_changes = 1;
}

/* set initial state interactively */
void set_initial_state(Game *g) {
    if (!g->board) { printf("Define board size first.\n"); return; }
    print_board(g);
    printf("Enter coordinates (x y), or -1 -1 to finish:\n");
    while (1) {
        int x, y;
        if (scanf("%d %d", &x, &y) != 2) { printf("Invalid input.\n"); flush_stdin_line(); return; }
        if (x == -1 && y == -1) { flush_stdin_line(); break; }
        if (y < 0 || y >= g->rows || x < 0 || x >= g->cols) { printf("Out of range.\n"); continue; }
        g->board[y][x] = 1;
        g->unsaved_changes = 1;
        print_board(g);
    }
}

/* load from file (format: rows cols, then rows lines of 0/1) */
int load_from_file(Game *g) {
    char fname[100];
    printf("Filename: ");
    if (scanf("%99s", fname) != 1) { flush_stdin_line(); return 0; }
    flush_stdin_line();
    FILE *fp = fopen(fname, "r");
    if (!fp) { printf("Could not open file.\n"); return 0; }
    int r, c;
    if (fscanf(fp, "%d %d\n", &r, &c) != 2) { printf("Invalid file format.\n"); fclose(fp); return 0; }
    if (r <= 0 || c <= 0 || r > MAX_SIZE || c > MAX_SIZE) { printf("Board size invalid in file.\n"); fclose(fp); return 0; }
    free_board(g);
    g->rows = r; g->cols = c;
    if (allocate_board(g) != 0) { printf("Allocation failed.\n"); fclose(fp); g->rows = g->cols = 0; return 0; }
    {
        char line[MAX_SIZE + 5];
        for (int i = 0; i < g->rows; i++) {
            if (!fgets(line, sizeof(line), fp)) { printf("Invalid board rows.\n"); fclose(fp); free_board(g); return 0; }
            for (int j = 0; j < g->cols && line[j] != '\0'; j++) g->board[i][j] = (line[j] == '1') ? 1 : 0;
        }
    }
    fclose(fp);
    g->unsaved_changes = 0;
    return 1;
}

/* save to file in same simple format */
int save_to_file(Game *g) {
    if (!g->board) { printf("No board to save.\n"); return 0; }
    char fname[100];
    printf("Filename: ");
    if (scanf("%99s", fname) != 1) { flush_stdin_line(); return 0; }
    flush_stdin_line();
    FILE *fp = fopen(fname, "w");
    if (!fp) { printf("Cannot save file.\n"); return 0; }
    fprintf(fp, "%d %d\n", g->rows, g->cols);
    for (int i = 0; i < g->rows; i++) {
        for (int j = 0; j < g->cols; j++) fprintf(fp, "%d", g->board[i][j]);
        fprintf(fp, "\n");
    }
    fclose(fp);
    g->unsaved_changes = 0;
    printf("Saved.\n");
    return 1;
}

/* -------------------- Simulation Modes -------------------- */

/* sequential (press ENTER for next, q then ENTER to quit) */
void simulate_sequential(Game *g) {
    if (!g->board) { printf("Define board first.\n"); return; }
    char yn;
    printf("Enable autosave? (y/n): ");
    if (scanf(" %c", &yn) != 1) { flush_stdin_line(); return; }
    g->autosave_enabled = (yn == 'y');
    flush_stdin_line();
    int generation = 0;
    char input[16];
    for (;;) {
        print_board(g);
        printf("Generation: %d\n", generation);
        printf("Press ENTER for next, q to quit.\n");
        if (!fgets(input, sizeof(input), stdin)) break;
        if (input[0] == 'q') break;
        step(g);
        generation++;
        if (g->autosave_enabled && generation % AUTOSAVE_INTERVAL == 0) {
            FILE *fp = fopen("autosave.txt", "w");
            if (fp) {
                fprintf(fp, "%d %d\n", g->rows, g->cols);
                for (int i = 0; i < g->rows; i++) {
                    for (int j = 0; j < g->cols; j++) fprintf(fp, "%d", g->board[i][j]);
                    fprintf(fp, "\n");
                }
                fclose(fp);
            }
        }
    }
}

/* continuous: POSIX nonblocking input if available, otherwise Windows-friendly fallback */
void simulate_continuous(Game *g) {
    if (!g->board) { printf("Define board first.\n"); return; }
    char yn;
    printf("Enable autosave? (y/n): ");
    if (scanf(" %c", &yn) != 1) { flush_stdin_line(); return; }
    g->autosave_enabled = (yn == 'y');
    flush_stdin_line();
    int generation = 0;
#if !defined(_WIN32)
    /* POSIX path: enable nonblocking stdin to detect 'q' */
    int flags = fcntl(STDIN_FILENO, F_GETFL, 0);
    fcntl(STDIN_FILENO, F_SETFL, flags | O_NONBLOCK);
    printf("Press q + ENTER to stop.\n");
    for (;;) {
        print_board(g);
        printf("Generation: %d\n", generation);
        delay_ms(500);
        int ch = fgetc(stdin);
        if (ch == 'q' || ch == 'Q') break;
        step(g);
        generation++;
        if (g->autosave_enabled && generation % AUTOSAVE_INTERVAL == 0) {
            FILE *fp = fopen("autosave.txt", "w");
            if (fp) {
                fprintf(fp, "%d %d\n", g->rows, g->cols);
                for (int i = 0; i < g->rows; i++) {
                    for (int j = 0; j < g->cols; j++) fprintf(fp, "%d", g->board[i][j]);
                    fprintf(fp, "\n");
                }
                fclose(fp);
            }
        }
    }
    /* restore flags */
    fcntl(STDIN_FILENO, F_SETFL, flags);
#else
    /* Windows or environments without fcntl: ask how many generations to run */
    int gens = 0;
    printf("Enter number of generations to run (0 = run until manual stop by closing program): ");
    if (scanf("%d", &gens) != 1) { flush_stdin_line(); return; }
    flush_stdin_line();
    if (gens <= 0) gens = 100000000; /* effectively "long run" — user can Ctrl+C to stop */
    for (int gno = 0; gno < gens; gno++) {
        print_board(g);
        printf("Generation: %d (run %d of %d)\n", generation, gno+1, gens);
        delay_ms(500);
        step(g);
        generation++;
        if (g->autosave_enabled && generation % AUTOSAVE_INTERVAL == 0) {
            FILE *fp = fopen("autosave.txt", "w");
            if (fp) {
                fprintf(fp, "%d %d\n", g->rows, g->cols);
                for (int i = 0; i < g->rows; i++) {
                    for (int j = 0; j < g->cols; j++) fprintf(fp, "%d", g->board[i][j]);
                    fprintf(fp, "\n");
                }
                fclose(fp);
            }
        }
    }
#endif
}

/* -------------------- Exit Handling -------------------- */

void exit_program(Game *g) {
    if (!g->unsaved_changes) { printf("Goodbye.\n"); exit(0); }
    char yn;
    printf("You have unsaved changes. Save before exit? (y/n): ");
    if (scanf(" %c", &yn) != 1) { flush_stdin_line(); return; }
    flush_stdin_line();
    if (yn == 'y' || yn == 'Y') save_to_file(g);
    printf("Goodbye.\n");
    exit(0);
}

/* -------------------- Main Menu -------------------- */

int main(void) {
    Game game;
    memset(&game, 0, sizeof(game));
    for (;;) {
        printf("\n=== Conway's Game of Life ===\n");
        printf("1. Define board size\n");
        printf("2. Set initial state manually\n");
        printf("3. Load initial state from file\n");
        printf("4. Save current state to file\n");
        printf("5. Start simulation (sequentially)\n");
        printf("6. Start simulation (continuously)\n");
        printf("7. Exit program\n");
        printf("Choice: ");
        int choice;
        if (scanf("%d", &choice) != 1) { printf("Invalid input.\n"); flush_stdin_line(); continue; }
        flush_stdin_line();
        switch (choice) {
            case 1: define_board_size(&game); break;
            case 2: set_initial_state(&game); break;
            case 3: if (!load_from_file(&game)) puts("Load failed."); else puts("Loaded."); break;
            case 4: save_to_file(&game); break;
            case 5: simulate_sequential(&game); break;
            case 6: simulate_continuous(&game); break;
            case 7: exit_program(&game); break;
            default: printf("Invalid option.\n");
        }
    }
    free_board(&game);
    return 0;
}

