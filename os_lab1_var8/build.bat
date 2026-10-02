@echo off
gcc -std=c11 -O2 -Wall -Wextra -o parent.exe parent.c
if errorlevel 1 exit /b 1
gcc -std=c11 -O2 -Wall -Wextra -o child.exe child.c
if errorlevel 1 exit /b 1
echo build ok
