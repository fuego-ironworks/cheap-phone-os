/* /proc/cmdline ends in a newline, including after the last option. */
static int token(const char *line, const char *key)
{
    while (*line) {
        while (*line && *line <= ' ')
            ++line;
        unsigned n = 0;
        while (key[n] && line[n] == key[n])
            ++n;
        if (!key[n] && (line[n] <= ' '))
            return 1;
        while (*line > ' ')
            ++line;
    }
    return 0;
}
