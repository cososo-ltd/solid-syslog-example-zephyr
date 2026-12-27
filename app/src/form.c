/* Reads the fields of a form a browser posted. */
#include "form.h"

#include <ctype.h>
#include <string.h>

#define ENCODED_BYTE_LENGTH 3

static bool decode(const char* value, size_t length, char* text, size_t size);
static char byte_of(const char* digits);
static int hex_value(char digit);

const char* form_field(const char* form, const char* name)
{
    size_t name_length = strlen(name);
    const char* field = form;
    const char* value = NULL;

    while ((value == NULL) && (*field != '\0'))
    {
        if ((strncmp(field, name, name_length) == 0) && (field[name_length] == '='))
        {
            value = &field[name_length + 1];
        }
        else
        {
            field += strcspn(field, "&");
            field += (*field == '&') ? 1 : 0;
        }
    }
    return value;
}

bool form_read_text(const char* form, const char* name, char* text, size_t size)
{
    const char* value = form_field(form, name);
    bool read = (value != NULL) && decode(value, strcspn(value, "&"), text, size);

    if (!read)
    {
        text[0] = '\0';
    }
    return read;
}

/* Each pass makes one character of the text, from one character of the value
 * or from the three that encode a byte. */
static bool decode(const char* value, size_t length, char* text, size_t size)
{
    size_t taken = 0;
    size_t written = 0;
    bool decoded = true;

    while (decoded && (taken < length))
    {
        char byte = (value[taken] == '+') ? ' ' : value[taken];
        size_t used = 1;

        if (value[taken] == '%')
        {
            used = ENCODED_BYTE_LENGTH;
            byte = ((length - taken) >= ENCODED_BYTE_LENGTH) ? byte_of(&value[taken + 1]) : '\0';
        }

        decoded = (byte != '\0') && ((written + 1) < size);
        if (decoded)
        {
            text[written] = byte;
            written++;
            taken += used;
        }
    }
    text[written] = '\0';
    return decoded;
}

/* The byte two hexadecimal digits give, or zero where either is not one. */
static char byte_of(const char* digits)
{
    int high = hex_value(digits[0]);
    int low = hex_value(digits[1]);

    return ((high >= 0) && (low >= 0)) ? (char)((high << 4) | low) : '\0';
}

static int hex_value(char digit)
{
    static const char digits[] = "0123456789abcdef";
    const char* found = (digit != '\0') ? strchr(digits, tolower((unsigned char)digit)) : NULL;

    return (found != NULL) ? (int)(found - digits) : -1;
}
