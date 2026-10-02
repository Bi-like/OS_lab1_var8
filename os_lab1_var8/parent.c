/* ОС, лабораторная работа 1, вариант 8.
   Родитель открывает файл и подменяет им stdin дочернего процесса.
   stdout дочернего процесса смотрит в анонимный канал.
   Родитель читает канал и печатает это в свой stdout.
   Деление на 0 проверяет ребёнок; после этого завершаются оба. */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

static void trim_line(char *text) {
    size_t length = strlen(text);
    while (length > 0) {
        char ch = text[length - 1];
        if (ch != '\n' && ch != '\r' && ch != ' ' && ch != '\t') {
            break;
        }
        text[--length] = '\0';
    }
}

static void print_last_error(const char *where) {
    fprintf(stderr, "%s: код %lu\n", where, GetLastError());
}

static HANDLE inheritable_copy(HANDLE source) {
    HANDLE copy = NULL;
    if (source == NULL || source == INVALID_HANDLE_VALUE) {
        return NULL;
    }
    if (!DuplicateHandle(GetCurrentProcess(), source, GetCurrentProcess(), &copy,
                         0, TRUE, DUPLICATE_SAME_ACCESS)) {
        return NULL;
    }
    return copy;
}

static int build_child_path(char *path, size_t capacity) {
    char *slash;
    DWORD length = GetModuleFileNameA(NULL, path, (DWORD)capacity);
    if (length == 0 || length >= capacity) {
        print_last_error("GetModuleFileName");
        return 0;
    }
    slash = strrchr(path, '\\');
    if (slash == NULL) {
        slash = strrchr(path, '/');
    }
    if (slash == NULL) {
        if (capacity <= strlen("child.exe")) {
            return 0;
        }
        memcpy(path, "child.exe", 10);
        return 1;
    }
    if ((size_t)(slash - path) + 1 + strlen("child.exe") >= capacity) {
        fprintf(stderr, "Слишком длинный путь к child.exe\n");
        return 0;
    }
    memcpy(slash + 1, "child.exe", 10);
    return 1;
}

static int read_filename(int argc, char **argv, char *filename, size_t capacity) {
    if (argc >= 2) {
        if (strlen(argv[1]) >= capacity) {
            fprintf(stderr, "Слишком длинное имя файла\n");
            return 0;
        }
        memcpy(filename, argv[1], strlen(argv[1]) + 1);
        return 1;
    }
    printf("Введите имя файла:\n");
    fflush(stdout);
    if (fgets(filename, (int)capacity, stdin) == NULL) {
        fprintf(stderr, "Имя файла не прочитано\n");
        return 0;
    }
    trim_line(filename);
    if (filename[0] == '\0') {
        fprintf(stderr, "Пустое имя файла\n");
        return 0;
    }
    return 1;
}

static int copy_pipe(HANDLE pipe, HANDLE out) {
    char buffer[4096];
    for (;;) {
        DWORD got = 0;
        DWORD written = 0;
        DWORD done = 0;
        if (!ReadFile(pipe, buffer, sizeof(buffer), &got, NULL)) {
            DWORD code = GetLastError();
            if (code == ERROR_BROKEN_PIPE || code == ERROR_HANDLE_EOF) {
                return 1;
            }
            print_last_error("Чтение канала");
            return 0;
        }
        if (got == 0) {
            return 1;
        }
        while (done < got) {
            if (!WriteFile(out, buffer + done, got - done, &written, NULL) || written == 0) {
                print_last_error("Запись результата");
                return 0;
            }
            done += written;
        }
    }
}

int main(int argc, char **argv) {
    char filename[1024];
    char child_path[MAX_PATH];
    char command[MAX_PATH + 8];
    HANDLE file = INVALID_HANDLE_VALUE;
    HANDLE read_pipe = NULL;
    HANDLE write_pipe = NULL;
    HANDLE child_err = NULL;
    HANDLE process = NULL;
    SECURITY_ATTRIBUTES inherit;
    STARTUPINFOA startup;
    PROCESS_INFORMATION info;
    int exit_code = 0;

    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    ZeroMemory(&info, sizeof(info));

    if (!read_filename(argc, argv, filename, sizeof(filename))) {
        return 1;
    }
    if (!build_child_path(child_path, sizeof(child_path))) {
        return 1;
    }

    inherit.nLength = sizeof(inherit);
    inherit.lpSecurityDescriptor = NULL;
    inherit.bInheritHandle = TRUE;

    file = CreateFileA(filename, GENERIC_READ, FILE_SHARE_READ, &inherit, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        print_last_error("Не удалось открыть файл");
        return 1;
    }
    if (!CreatePipe(&read_pipe, &write_pipe, &inherit, 0)) {
        print_last_error("CreatePipe");
        exit_code = 1;
        goto cleanup;
    }
    /* Читающий конец родителю. Ребёнок не должен его наследовать, иначе канал не закроется. */
    if (!SetHandleInformation(read_pipe, HANDLE_FLAG_INHERIT, 0)) {
        print_last_error("SetHandleInformation");
        exit_code = 1;
        goto cleanup;
    }

    child_err = inheritable_copy(GetStdHandle(STD_ERROR_HANDLE));
    if (child_err == NULL) {
        print_last_error("Не удалось подготовить stderr");
        exit_code = 1;
        goto cleanup;
    }

    ZeroMemory(&startup, sizeof(startup));
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = file;
    startup.hStdOutput = write_pipe;
    startup.hStdError = child_err;

    snprintf(command, sizeof(command), "\"%s\"", child_path);
    if (!CreateProcessA(child_path, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &info)) {
        print_last_error("CreateProcess");
        exit_code = 1;
        goto cleanup;
    }
    process = info.hProcess;
    CloseHandle(info.hThread);
    CloseHandle(file);
    file = INVALID_HANDLE_VALUE;
    CloseHandle(write_pipe);
    write_pipe = NULL;
    CloseHandle(child_err);
    child_err = NULL;

    if (!copy_pipe(read_pipe, GetStdHandle(STD_OUTPUT_HANDLE))) {
        exit_code = 1;
    }

    WaitForSingleObject(process, INFINITE);
    if (exit_code == 0) {
        DWORD child_code = 0;
        if (!GetExitCodeProcess(process, &child_code)) {
            print_last_error("GetExitCodeProcess");
            exit_code = 1;
        } else if (child_code != 0) {
            exit_code = child_code > 255 ? 1 : (int)child_code;
        }
    }

cleanup:
    if (file != INVALID_HANDLE_VALUE) {
        CloseHandle(file);
    }
    if (read_pipe != NULL) {
        CloseHandle(read_pipe);
    }
    if (write_pipe != NULL) {
        CloseHandle(write_pipe);
    }
    if (child_err != NULL) {
        CloseHandle(child_err);
    }
    if (process != NULL) {
        CloseHandle(process);
    }
    return exit_code;
}
