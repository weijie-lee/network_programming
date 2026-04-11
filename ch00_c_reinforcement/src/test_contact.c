/**
 * @file test_contact.c
 * @brief Automated test suite for the contact book library.
 *
 * Each test prints PASS or FAIL.  The program returns 0 if every test
 * passes, or 1 if any test fails.
 */

#include "contact.h"
#include <unistd.h>   /* unlink() */

/* ----------------------------- Test Helpers ------------------------------- */

static int g_tests_run    = 0;
static int g_tests_passed = 0;
static int g_tests_failed = 0;

#define TEST_ASSERT(cond, msg) do {                                         \
    g_tests_run++;                                                          \
    if (cond) {                                                             \
        printf("  PASS: %s\n", msg);                                        \
        g_tests_passed++;                                                   \
    } else {                                                                \
        printf("  FAIL: %s  (line %d)\n", msg, __LINE__);                   \
        g_tests_failed++;                                                   \
    }                                                                       \
} while (0)

/**
 * Helper: create a Contact with the given fields.
 */
static Contact make_contact(const char *name, const char *phone,
                            const char *email, const char *address)
{
    Contact c;
    memset(&c, 0, sizeof(c));
    strncpy(c.name,    name,    NAME_MAX_LEN    - 1);
    strncpy(c.phone,   phone,   PHONE_MAX_LEN   - 1);
    strncpy(c.email,   email,   EMAIL_MAX_LEN   - 1);
    strncpy(c.address, address, ADDRESS_MAX_LEN - 1);
    return c;
}

/* ----------------------------- Test Cases -------------------------------- */

/**
 * Test initialization and destruction.
 */
static void test_init_destroy(void)
{
    printf("\n[test_init_destroy]\n");

    ContactBook book;
    int rc = contact_book_init(&book, 4);
    TEST_ASSERT(rc == 0,           "init returns 0");
    TEST_ASSERT(book.count == 0,   "count is 0 after init");
    TEST_ASSERT(book.capacity == 4,"capacity matches requested value");
    TEST_ASSERT(book.contacts != NULL, "contacts pointer is non-NULL");

    contact_book_destroy(&book);
    TEST_ASSERT(book.contacts == NULL, "contacts pointer is NULL after destroy");
    TEST_ASSERT(book.count == 0,       "count is 0 after destroy");

    /* Invalid arguments */
    rc = contact_book_init(NULL, 4);
    TEST_ASSERT(rc == -1, "init with NULL book returns -1");
    rc = contact_book_init(&book, 0);
    TEST_ASSERT(rc == -1, "init with 0 capacity returns -1");
}

/**
 * Test adding contacts and automatic capacity growth.
 */
static void test_add(void)
{
    printf("\n[test_add]\n");

    ContactBook book;
    contact_book_init(&book, 2);  /* small capacity to trigger growth */

    Contact c1 = make_contact("Alice",   "111", "alice@test.com",   "Addr1");
    Contact c2 = make_contact("Bob",     "222", "bob@test.com",     "Addr2");
    Contact c3 = make_contact("Charlie", "333", "charlie@test.com", "Addr3");

    TEST_ASSERT(contact_book_add(&book, &c1) == 0, "add Alice succeeds");
    TEST_ASSERT(contact_book_add(&book, &c2) == 0, "add Bob succeeds");
    TEST_ASSERT(book.count == 2, "count is 2 after two adds");

    /* This add should trigger realloc (capacity was 2) */
    TEST_ASSERT(contact_book_add(&book, &c3) == 0, "add Charlie (triggers realloc) succeeds");
    TEST_ASSERT(book.count == 3,    "count is 3 after three adds");
    TEST_ASSERT(book.capacity >= 3, "capacity grew to accommodate third element");

    /* Verify stored data */
    TEST_ASSERT(strcmp(book.contacts[0].name, "Alice")   == 0, "first contact is Alice");
    TEST_ASSERT(strcmp(book.contacts[2].name, "Charlie") == 0, "third contact is Charlie");

    contact_book_destroy(&book);
}

/**
 * Test search with partial matching.
 */
static void test_search(void)
{
    printf("\n[test_search]\n");

    ContactBook book;
    contact_book_init(&book, 8);

    contact_book_add(&book, &(Contact){.name="Alice Johnson",  .phone="111",
                                        .email="alice@x.com",  .address="A"});
    contact_book_add(&book, &(Contact){.name="Bob Smith",      .phone="222",
                                        .email="bob@x.com",    .address="B"});
    contact_book_add(&book, &(Contact){.name="Alice Wang",     .phone="333",
                                        .email="awang@x.com",  .address="C"});

    Contact results[8];

    /* Partial match: "Alice" should match two contacts */
    int found = contact_book_search(&book, "Alice", results, 8);
    TEST_ASSERT(found == 2, "search 'Alice' finds 2 contacts");

    /* Exact substring: "Bob" should match one */
    found = contact_book_search(&book, "Bob", results, 8);
    TEST_ASSERT(found == 1, "search 'Bob' finds 1 contact");
    TEST_ASSERT(strcmp(results[0].name, "Bob Smith") == 0,
                "search 'Bob' returns Bob Smith");

    /* No match */
    found = contact_book_search(&book, "Zara", results, 8);
    TEST_ASSERT(found == 0, "search 'Zara' finds 0 contacts");

    contact_book_destroy(&book);
}

/**
 * Test modify operation.
 */
static void test_modify(void)
{
    printf("\n[test_modify]\n");

    ContactBook book;
    contact_book_init(&book, 4);

    Contact c = make_contact("Dave", "444", "dave@test.com", "OldAddr");
    contact_book_add(&book, &c);

    Contact new_c = make_contact("Dave Updated", "555", "dave2@test.com", "NewAddr");
    int rc = contact_book_modify(&book, "Dave", &new_c);
    TEST_ASSERT(rc == 0, "modify existing contact returns 0");
    TEST_ASSERT(strcmp(book.contacts[0].name, "Dave Updated") == 0,
                "name updated correctly");
    TEST_ASSERT(strcmp(book.contacts[0].phone, "555") == 0,
                "phone updated correctly");

    /* Modify non-existent contact */
    rc = contact_book_modify(&book, "Nobody", &new_c);
    TEST_ASSERT(rc == -1, "modify non-existent contact returns -1");

    contact_book_destroy(&book);
}

/**
 * Test delete operation.
 */
static void test_delete(void)
{
    printf("\n[test_delete]\n");

    ContactBook book;
    contact_book_init(&book, 8);

    Contact c1 = make_contact("Eve",   "111", "eve@x.com",   "A");
    Contact c2 = make_contact("Frank", "222", "frank@x.com", "B");
    Contact c3 = make_contact("Grace", "333", "grace@x.com", "C");
    contact_book_add(&book, &c1);
    contact_book_add(&book, &c2);
    contact_book_add(&book, &c3);

    /* Delete the middle element */
    int rc = contact_book_delete(&book, "Frank");
    TEST_ASSERT(rc == 0, "delete Frank returns 0");
    TEST_ASSERT(book.count == 2, "count is 2 after deletion");

    /* Grace should have shifted left */
    TEST_ASSERT(strcmp(book.contacts[1].name, "Grace") == 0,
                "Grace shifted to index 1");

    /* Delete non-existent */
    rc = contact_book_delete(&book, "Nobody");
    TEST_ASSERT(rc == -1, "delete non-existent returns -1");

    /* Delete remaining contacts */
    contact_book_delete(&book, "Eve");
    contact_book_delete(&book, "Grace");
    TEST_ASSERT(book.count == 0, "count is 0 after deleting all");

    contact_book_destroy(&book);
}

/**
 * Test binary file save and load round-trip.
 */
static void test_save_load(void)
{
    printf("\n[test_save_load]\n");

    const char *tmpfile = "/tmp/test_contacts.dat";

    /* Build a book and save it */
    ContactBook book;
    contact_book_init(&book, 4);
    contact_book_add(&book, &(Contact){.name="Hank",  .phone="111",
                                        .email="h@x.com",  .address="H-addr"});
    contact_book_add(&book, &(Contact){.name="Ivy",   .phone="222",
                                        .email="i@x.com",  .address="I-addr"});

    int rc = contact_book_save(&book, tmpfile);
    TEST_ASSERT(rc == 0, "save returns 0");
    contact_book_destroy(&book);

    /* Load into a fresh book and verify */
    ContactBook loaded;
    contact_book_init(&loaded, 1);
    rc = contact_book_load(&loaded, tmpfile);
    TEST_ASSERT(rc == 0,            "load returns 0");
    TEST_ASSERT(loaded.count == 2,  "loaded count is 2");
    TEST_ASSERT(strcmp(loaded.contacts[0].name, "Hank") == 0,
                "first loaded contact is Hank");
    TEST_ASSERT(strcmp(loaded.contacts[1].email, "i@x.com") == 0,
                "second loaded contact email matches");

    contact_book_destroy(&loaded);
    unlink(tmpfile);  /* clean up temp file */
}

/**
 * Test edge cases: empty book operations.
 */
static void test_empty_book(void)
{
    printf("\n[test_empty_book]\n");

    ContactBook book;
    contact_book_init(&book, 4);

    /* Search in empty book */
    Contact results[4];
    int found = contact_book_search(&book, "anyone", results, 4);
    TEST_ASSERT(found == 0, "search in empty book returns 0");

    /* Delete from empty book */
    int rc = contact_book_delete(&book, "nobody");
    TEST_ASSERT(rc == -1, "delete from empty book returns -1");

    /* Modify in empty book */
    Contact c = make_contact("X", "0", "x@x.com", "X");
    rc = contact_book_modify(&book, "X", &c);
    TEST_ASSERT(rc == -1, "modify in empty book returns -1");

    /* Save empty book and load it back */
    const char *tmpfile = "/tmp/test_empty.dat";
    rc = contact_book_save(&book, tmpfile);
    TEST_ASSERT(rc == 0, "save empty book returns 0");

    ContactBook loaded;
    contact_book_init(&loaded, 4);
    rc = contact_book_load(&loaded, tmpfile);
    TEST_ASSERT(rc == 0,            "load empty book returns 0");
    TEST_ASSERT(loaded.count == 0,  "loaded empty book has count 0");

    contact_book_destroy(&loaded);
    contact_book_destroy(&book);
    unlink(tmpfile);
}

/**
 * Test loading from a non-existent file.
 */
static void test_load_nonexistent(void)
{
    printf("\n[test_load_nonexistent]\n");

    ContactBook book;
    contact_book_init(&book, 4);

    int rc = contact_book_load(&book, "/tmp/this_file_does_not_exist_12345.dat");
    TEST_ASSERT(rc == -1, "load non-existent file returns -1");
    /* Book should still be usable */
    TEST_ASSERT(book.count == 0, "book is still valid after failed load");

    contact_book_destroy(&book);
}

/* ----------------------------- Main --------------------------------------- */

int main(void)
{
    printf("=== Contact Book Test Suite ===\n");

    test_init_destroy();
    test_add();
    test_search();
    test_modify();
    test_delete();
    test_save_load();
    test_empty_book();
    test_load_nonexistent();

    printf("\n=== Summary: %d/%d passed, %d failed ===\n",
           g_tests_passed, g_tests_run, g_tests_failed);

    return (g_tests_failed == 0) ? 0 : 1;
}
