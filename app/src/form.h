/* A form as a browser posts it: name=value&name=value, with the characters a
 * URL keeps for itself percent-encoded. */
#ifndef FORM_H
#define FORM_H

#include <stdbool.h>
#include <stddef.h>

/* Where the named field's value starts in the form, which is terminated, or
 * NULL where the form has no such field. The value ends at the next '&' or
 * at the form's end, and is still encoded. */
const char* form_field(const char* form, const char* name);

/* Decodes the named field's value into text, with its terminator: '+' is a
 * space and "%41" the byte 0x41. False, and an empty text, where the form has
 * no such field, where the value does not fit, and where its encoding is
 * broken or gives a zero byte. */
bool form_read_text(const char* form, const char* name, char* text, size_t size);

#endif /* FORM_H */
