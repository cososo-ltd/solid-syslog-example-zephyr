/* The login. What a browser typed into the form is the least trusted input
 * the device takes, so the code that reads it runs on a thread of its own in
 * user mode. There it has its own stack and the two queues it is granted, and
 * is kept out of the kernel's memory and the rest of the application's: a
 * fault in reading the form can neither read nor alter what they hold in RAM.
 * The flash stays readable from user mode, so this does not hide what the
 * image holds. The server's thread hands it each form and waits for its
 * answer.
 *
 * It is granted the logger's channel as well, by login_start(), and the
 * logger's own memory is kept from it as the rest is. */
#include "login.h"

#include <ctype.h>
#include <stdint.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include "SolidSyslogChannel.h"
#include "SolidSyslogSdElement.h"
#include "SolidSyslogSdValue.h"
#include "SolidSyslogStructuredDataDefinition.h"
#include "SolidSyslogZephyrChannel.h"
#include "SolidSyslogZephyrLogger.h"

#include "form.h"
#include "structured_data.h"

/* 1312 bytes measured. */
#define LOGIN_STACK_SIZE 2048
#define LOGIN_PRIORITY K_PRIO_PREEMPT(8)
#define LOGIN_ANSWER_WAIT K_SECONDS(1)
#define LOGIN_FIELD_SIZE 32

/* Room for the line that says how an attempt ended. */
#define LOGIN_REPORT_SIZE 96

/* An example's shortcut: one user, with the password in the source. A product
 * keeps a salted hash of each password, and keeps it out of the image. */
static const char expected_user[LOGIN_FIELD_SIZE] = LOGIN_USER;
static const char expected_password[LOGIN_FIELD_SIZE] = "example-only";

struct attempt
{
    uint32_t number;
    /* With room for the terminator after the longest form. */
    char form[LOGIN_FORM_SIZE + 1];
    char peer[LOGIN_PEER_SIZE];
};

struct answer
{
    uint32_t number;
    bool accepted;
};

/* What an attempt's record carries as structured data of its own, beside
 * its text: [login@32473 user="admin" from="192.0.2.1"]. */
struct attempt_data
{
    /* First, so that the logger's pointer to it is a pointer to this. */
    struct SolidSyslogStructuredData data;
    const char* user;
    const char* peer;
};

static bool wait_for_answer(uint32_t number);
static void serve(void* unused1, void* unused2, void* unused3);
static void read_field(const char* form, const char* name, char* value);
static bool is_accepted(const char* user, const char* password);
static bool is_same(const char* given, const char* expected);
static void report(bool accepted, const char* user, const char* peer);
static void write_attempt(struct SolidSyslogStructuredData* self, struct SolidSyslogSdElement* element);

K_MSGQ_DEFINE(attempts, sizeof(struct attempt), 1, 4);
K_MSGQ_DEFINE(answers, sizeof(struct answer), 1, 4);
K_THREAD_DEFINE(login, LOGIN_STACK_SIZE, serve, NULL, NULL, NULL, LOGIN_PRIORITY, K_USER, 0);
K_THREAD_ACCESS_GRANT(login, &attempts, &answers);

/* The logger is out of reach of a thread in user mode. Such a thread logs
 * through the logger's channel, which lives in a partition of its own, and
 * the login's thread is in Zephyr's default memory domain. */
void login_start(void)
{
    int result = k_mem_domain_add_partition(&k_mem_domain_default, &SolidSyslogZephyrChannelPartition);

    if (result != 0)
    {
        printk("the login was not given the logger's channel: %d\n", result);
    }
}

bool login_check(const char* form, size_t length, const char* peer)
{
    static uint32_t attempts_made;
    struct attempt attempt = {0};
    bool accepted = false;

    if (length < sizeof(attempt.form))
    {
        attempts_made++;
        attempt.number = attempts_made;
        memcpy(attempt.form, form, length);
        snprintk(attempt.peer, sizeof(attempt.peer), "%s", peer);

        /* An answer left by a caller that stopped waiting makes way for this
         * one's. */
        k_msgq_purge(&answers);
        if (k_msgq_put(&attempts, &attempt, K_NO_WAIT) == 0)
        {
            accepted = wait_for_answer(attempt.number);
        }
    }
    return accepted;
}

/* An answer is taken only as the answer to the attempt it numbers: one that
 * comes late, to an attempt whose caller has gone, is passed over. */
static bool wait_for_answer(uint32_t number)
{
    struct answer answer = {0};
    bool answered = false;

    while (!answered && (k_msgq_get(&answers, &answer, LOGIN_ANSWER_WAIT) == 0))
    {
        answered = answer.number == number;
    }
    return answered && answer.accepted;
}

/* The login's thread, in user mode. */
static void serve(void* unused1, void* unused2, void* unused3)
{
    struct attempt attempt;
    char user[LOGIN_FIELD_SIZE];
    char password[LOGIN_FIELD_SIZE];
    struct answer answer;

    ARG_UNUSED(unused1);
    ARG_UNUSED(unused2);
    ARG_UNUSED(unused3);

    for (;;)
    {
        (void)k_msgq_get(&attempts, &attempt, K_FOREVER);
        read_field(attempt.form, "user", user);
        read_field(attempt.form, "password", password);
        answer.number = attempt.number;
        answer.accepted = is_accepted(user, password);

        report(answer.accepted, user, attempt.peer);

        /* Waits for room, which the next attempt makes if nobody took the
         * last answer. */
        (void)k_msgq_put(&answers, &answer, K_FOREVER);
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
    const char* from = form_field(form, name);
    size_t length = (from != NULL) ? strcspn(from, "&") : 0;

    memset(value, 0, LOGIN_FIELD_SIZE);
    if (length < LOGIN_FIELD_SIZE)
    {
        for (size_t i = 0; i < length; i++)
        {
            value[i] = isgraph((unsigned char)from[i]) ? from[i] : '?';
        }
    }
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

/* Says on the console and to the collector how an attempt ended. The record
 * is made during the call, from texts on this thread's own stack, and its
 * structured data is too. */
static void report(bool accepted, const char* user, const char* peer)
{
    char text[LOGIN_REPORT_SIZE];
    struct attempt_data attempt = {.data = {write_attempt}, .user = user, .peer = peer};
    struct SolidSyslogStructuredData* own[] = {&attempt.data};
    const struct SolidSyslogMessage message = {
        .Facility = SOLIDSYSLOG_FACILITY_AUTH,
        .Severity = accepted ? SOLIDSYSLOG_SEVERITY_INFORMATIONAL : SOLIDSYSLOG_SEVERITY_WARNING,
        .MessageId = accepted ? "LOGIN_ACCEPTED" : "LOGIN_REFUSED",
        .Msg = text,
    };

    snprintk(text, sizeof(text), "login %s: user %s from %s", accepted ? "accepted" : "refused", user, peer);
    printk("%s\n", text);
    SolidSyslogChannel_LogWithSd(SolidSyslogZephyrLogger_GetChannel(), &message, own, ARRAY_SIZE(own));
}

/* The channel calls this during the call above, on this thread and in user
 * mode, and writes what it is given on this thread's stack. */
static void write_attempt(struct SolidSyslogStructuredData* self, struct SolidSyslogSdElement* element)
{
    const struct attempt_data* attempt = CONTAINER_OF(self, struct attempt_data, data);

    SolidSyslogSdElement_Begin(element, "login", EXAMPLE_ENTERPRISE_NUMBER);
    SolidSyslogSdValue_String(SolidSyslogSdElement_Param(element, "user"), attempt->user);
    SolidSyslogSdValue_String(SolidSyslogSdElement_Param(element, "from"), attempt->peer);
    SolidSyslogSdElement_End(element);
}
