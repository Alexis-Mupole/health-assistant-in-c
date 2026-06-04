# Contributing

Thank you for considering contributing to Health Assistant!

## Code Style

- **C99** standard
- Follow the existing style in `health_assistant.c`:
  - K&R indentation (4 spaces, no tabs)
  - `static` functions where possible
  - English identifiers and comments
  - `snake_case` for functions and variables
  - `UPPER_CASE` for macros and constants
- **No warnings** — the project compiles with `-Wall -Wextra` cleanly
- Test your changes by compiling with both MinGW-w64 and MSVC if possible

## Adding a New Reminder

1. Add a new entry to the `REMINDERS[]` array
2. Add corresponding config keys in `load_default_config()` / `load_config()` / `save_config()`
3. Add INI keys in the `.rc` dialog if user-configurable
4. Update the tooltip string in `update_tooltip()`

## Pull Request Process

1. Fork the repository
2. Create a feature branch (`git checkout -b feature/my-feature`)
3. Commit your changes with clear messages
4. Ensure the code compiles with zero warnings
5. Open a Pull Request describing your changes

## Reporting Issues

- Check that the issue hasn't already been reported
- Include your Windows version and build environment
- Attach the `health_assistant.log` file if available
- Describe the expected vs actual behavior

## Resources

- [Win32 API Documentation](https://learn.microsoft.com/en-us/windows/win32/)
- [Microsoft SAPI](https://learn.microsoft.com/en-us/previous-versions/windows/desktop/ee125663(v=vs.85))
