/* The login. What a browser typed into the form is the least trusted input
 * the device takes, so the code that reads it runs on a thread of its own in
 * user mode. There it has its own stack and the two queues it is granted, and
 * can reach nothing else: not the kernel's memory, and not the session key.
 * The server's thread hands it each form and waits for its answer. */
#include "login.h"

#include <ctype.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

/* 512 bytes measured. */
#define LOGIN_STACK_SIZE 1024
#define LOGIN_PRIORITY K_PRIO_PREEMPT(8)
#define LOGIN_ANSWER_WAIT K_SECONDS(1)
#define LOGIN_FIELD_SIZE 32

/* An example's shortcut: one user, with the password in the source. A product
 * keeps a salted hash of each password, and keeps it out of the image. */
static const char expected_user[LOGIN_FIELD_SIZE] = "admin";
static const char expected_password[LOGIN_FIELD_SIZE] = "example-only";

struct attempt
{
    char form[LOGIN_FORM_SIZE];
    char peer[LOGIN_PEER_SIZE];
};

static void serve(void* unused1, void* unused2, void* unused3);
static void read_field(const char* form, const char* name, char* value);
static const char* find_field(const char* form, const char* name);
static bool is_accepted(const char* user, const char* password);
static bool is_same(const char* given, const char* expected);

K_MSGQ_DEFINE(attempts, sizeof(struct attempt), 1, 4);
K_MSGQ_DEFINE(answers, sizeof(bool), 1, 1);
K_THREAD_DEFINE(login, LOGIN_STACK_SIZE, serve, NULL, NULL, NULL, LOGIN_PRIORITY, K_USER, 0);
K_THREAD_ACCESS_GRANT(login, &attempts, &answers);

bool login_check(const char* form, size_t length, const char* peer)
{
    struct attempt attempt = {0};
    bool accepted = false;

    if (length < sizeof(attempt.form))
    {
        memcpy(attempt.form, form, length);
        snprintk(attempt.peer, sizeof(attempt.peer), "%s", peer);

        /* An answer that came after its caller stopped waiting is not this
         * form's. */
        k_msgq_purge(&answers);
        if (k_msgq_put(&attempts, &attempt, K_NO_WAIT) == 0)
        {
            (void)k_msgq_get(&answers, &accepted, LOGIN_ANSWER_WAIT);
        }
    }
    return accepted;
}

/* The login's thread, in user mode. */
static void serve(void* unused1, void* unused2, void* unused3)
{
    struct attempt attempt;
    char user[LOGIN_FIELD_SIZE];
    char password[LOGIN_FIELD_SIZE];
    bool accepted;

    ARG_UNUSED(unused1);
    ARG_UNUSED(unused2);
    ARG_UNUSED(unused3);

    for (;;)
    {
        (void)k_msgq_get(&attempts, &attempt, K_FOREVER);
        read_field(attempt.form, "user", user);
        read_field(attempt.form, "password", password);
        accepted = is_accepted(user, password);

        printk("login %s: user %s from %s\n", accepted ? "accepted" : "refused", user, attempt.peer);
        (void)k_msgq_put(&answers, &accepted, K_NO_WAIT);
    }
}

/* Copies the named field's value out of the form, filling the rest of the
 * value with zeros. A field that is absent, or too long to be the user or
 * the password, is left empty. A character that would not print is replaced,
 * since the user name goes to the console. The form's percent-encoding is
 * not undone: neither the user name nor the password has a character a
 * browser encodes. */
static void read_field(const char* form, const char* name, char* value)
{
    const char* from = find_field(form, name);
    size_t length = strcspn(from, "&");

    memset(value, 0, LOGIN_FIELD_SIZE);
    if (length < LOGIN_FIELD_SIZE)
    {
        for (size_t i = 0; i < length; i++)
        {
            value[i] = isgraph((unsigned char)from[i]) ? from[i] : '?';
        }
    }
}

/* Where the named field's value starts in the form, or the form's end where
 * the field is not there. */
static const char* find_field(const char* form, const char* name)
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
    return (value != NULL) ? value : field;
}

/* Both are compared whichever is wrong, so that a refusal takes as long for a
 * wrong user as for a wrong password. */
static bool is_accepted(const char* user, const char* password)
{
    bool user_matches = is_same(user, expected_user);
    bool password_matches = is_same(password, expected_password);

    return user_matches && password_matches;
}

/* Compares every byte of both fields whatever they hold, so that how long it
 * takes says nothing about where they first differ. */
static bool is_same(const char* given, const char* expected)
{
    unsigned char difference = 0;

    for (size_t i = 0; i < LOGIN_FIELD_SIZE; i++)
    {
        difference |= (unsigned char)(given[i] ^ expected[i]);
    }
    return difference == 0;
}
