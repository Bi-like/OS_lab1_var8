/* Дочерний процесс лабораторной 1, вариант 8.
   stdin — файл, который открыл родитель.
   stdout — канал pipe1. Сюда пишется результат деления.
   Деление на 0 проверяется здесь, затем процесс завершается. */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <errno.h>

typedef struct {
    HANDLE handle;
    char chunk[4096];
    DWORD filled;
    DWORD pos;
    int eof;
    int error;
} Input;

static void print_last_error(const char *where) {
    fprintf(stderr, "%s: код %lu\n", where, GetLastError());
}

static int input_byte(Input *input, char *out) {
    if (input->error) {
        return -1;
    }
    if (input->pos >= input->filled) {
        DWORD got = 0;
        if (input->eof) {
            return 0;
        }
        if (!ReadFile(input->handle, input->chunk, sizeof(input->chunk), &got, NULL)) {
            DWORD code = GetLastError();
            if (code == ERROR_BROKEN_PIPE || code == ERROR_HANDLE_EOF) {
                input->eof = 1;
                return 0;
            }
            input->error = 1;
            return -1;
        }
        if (got == 0) {
            input->eof = 1;
            return 0;
        }
        input->filled = got;
        input->pos = 0;
    }
    *out = input->chunk[input->pos++];
    return 1;
}

static int read_line(Input *input, char **line) {
    size_t length = 0;
    size_t capacity = 64;
    char *buffer = (char *)malloc(capacity);
    if (buffer == NULL) {
        return -1;
    }
    for (;;) {
        char ch;
        int got = input_byte(input, &ch);
        if (got < 0) {
            free(buffer);
            return -1;
        }
        if (got == 0) {
            if (length == 0) {
                free(buffer);
                return 0;
            }
            break;
        }
        if (ch == '\n') {
            break;
        }
        if (ch == '\r') {
            continue;
        }
        if (length + 1 >= capacity) {
            size_t next = capacity * 2;
            char *grown = (char *)realloc(buffer, next);
            if (grown == NULL) {
                free(buffer);
                return -1;
            }
            buffer = grown;
            capacity = next;
        }
        buffer[length++] = ch;
    }
    buffer[length] = '\0';
    *line = buffer;
    return 1;
}

static int parse_ints(const char *line, int **numbers, int *count) {
    const char *cursor = line;
    int *values = NULL;
    int size = 0;
    int capacity = 0;
    *numbers = NULL;
    *count = 0;
    while (*cursor != '\0') {
        char *end = NULL;
        long value;
        while (*cursor == ' ' || *cursor == '\t') {
            cursor++;
        }
        if (*cursor == '\0') {
            break;
        }
        errno = 0;
        value = strtol(cursor, &end, 10);
        if (end == cursor || errno == ERANGE || (*end != '\0' && *end != ' ' && *end != '\t')) {
            free(values);
            return 0;
        }
        if (value < INT_MIN || value > INT_MAX) {
            free(values);
            return 0;
        }
        if (size == capacity) {
            int next = capacity == 0 ? 8 : capacity * 2;
            int *grown = (int *)realloc(values, (size_t)next * sizeof(int));
            if (grown == NULL) {
                free(values);
                return 0;
            }
            values = grown;
            capacity = next;
        }
        values[size++] = (int)value;
        cursor = end;
    }
    *numbers = values;
    *count = size;
    return 1;
}

static int write_line(HANDLE out, const char *text) {
    char buffer[256];
    int length = snprintf(buffer, sizeof(buffer), "%s\n", text);
    DWORD written = 0;
    if (length < 0 || length >= (int)sizeof(buffer)) {
        return 0;
    }
    if (!WriteFile(out, buffer, (DWORD)length, &written, NULL) || written != (DWORD)length) {
        return 0;
    }
    return 1;
}

int main(void) {
    Input input;
    HANDLE output;
    DWORD console_mode;
    int exit_code = 0;

    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    ZeroMemory(&input, sizeof(input));
    input.handle = GetStdHandle(STD_INPUT_HANDLE);
    output = GetStdHandle(STD_OUTPUT_HANDLE);
    if (input.handle == NULL || input.handle == INVALID_HANDLE_VALUE ||
        output == NULL || output == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "Нет стандартных потоков\n");
        return 1;
    }
    if (GetConsoleMode(input.handle, &console_mode)) {
        fprintf(stderr, "child.exe запускается родительским процессом\n");
        return 1;
    }

    for (;;) {
        char *line = NULL;
        int *numbers = NULL;
        int count = 0;
        int read_state = read_line(&input, &line);
        long long value;
        int index;
        char result[64];
        if (read_state == 0) {
            break;
        }
        if (read_state < 0) {
            write_line(output, "Ошибка: не удалось прочитать файл");
            exit_code = 1;
            free(line);
            break;
        }
        if (!parse_ints(line, &numbers, &count)) {
            write_line(output, "Ошибка: некорректные данные");
            exit_code = 3;
            free(line);
            free(numbers);
            break;
        }
        free(line);
        if (count == 0) {
            free(numbers);
            continue;
        }
        value = numbers[0];
        for (index = 1; index < count; index++) {
            if (numbers[index] == 0) {
                write_line(output, "Ошибка: деление на 0");
                free(numbers);
                return 2;
            }
            value /= numbers[index];
        }
        free(numbers);
        snprintf(result, sizeof(result), "%lld", value);
        if (!write_line(output, result)) {
            print_last_error("Запись в канал");
            exit_code = 1;
            break;
        }
    }
    return exit_code;
}
