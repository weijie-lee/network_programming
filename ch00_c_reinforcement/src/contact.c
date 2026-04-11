/**
 * @file contact.c
 * @brief Implementation of the contact book API.
 *
 * Provides dynamic-array-based storage for contacts with full CRUD
 * operations, partial-match search, and binary file persistence.
 */

#include "contact.h"
#include <errno.h>

/* ======================== Lifecycle Functions ============================= */

/**
 * Initialize a ContactBook by allocating an array with the requested capacity.
 * All counters are zeroed.  Returns 0 on success, -1 on malloc failure.
 */
int contact_book_init(ContactBook *book, int capacity)
{
    if (!book || capacity <= 0) {
        fprintf(stderr, "contact_book_init: invalid arguments\n");
        return -1;
    }

    book->contacts = (Contact *)malloc(sizeof(Contact) * (size_t)capacity);
    if (!book->contacts) {
        perror("contact_book_init: malloc");
        return -1;
    }

    book->count    = 0;
    book->capacity = capacity;
    return 0;
}

/**
 * Free the heap-allocated contact array and zero out the struct
 * to prevent dangling-pointer usage.
 */
void contact_book_destroy(ContactBook *book)
{
    if (!book)
        return;

    free(book->contacts);
    book->contacts = NULL;
    book->count    = 0;
    book->capacity = 0;
}

/* ======================== CRUD Operations ================================ */

/**
 * Append a contact to the book.  If the array is full, double its capacity
 * via realloc.  Returns 0 on success, -1 on allocation failure.
 */
int contact_book_add(ContactBook *book, const Contact *contact)
{
    if (!book || !contact) {
        fprintf(stderr, "contact_book_add: NULL argument\n");
        return -1;
    }

    /* Grow the array when full */
    if (book->count >= book->capacity) {
        int new_cap = book->capacity * 2;
        Contact *tmp = (Contact *)realloc(book->contacts,
                                          sizeof(Contact) * (size_t)new_cap);
        if (!tmp) {
            perror("contact_book_add: realloc");
            return -1;
        }
        book->contacts = tmp;
        book->capacity = new_cap;
    }

    /* Copy the contact into the next available slot */
    book->contacts[book->count] = *contact;
    book->count++;
    return 0;
}

/**
 * Remove the first contact whose name matches exactly.
 * Shifts all subsequent elements left to fill the gap.
 * Returns 0 on success, -1 if no matching contact is found.
 */
int contact_book_delete(ContactBook *book, const char *name)
{
    if (!book || !name) {
        fprintf(stderr, "contact_book_delete: NULL argument\n");
        return -1;
    }

    for (int i = 0; i < book->count; i++) {
        if (strcmp(book->contacts[i].name, name) == 0) {
            /* Shift remaining elements one position to the left */
            for (int j = i; j < book->count - 1; j++) {
                book->contacts[j] = book->contacts[j + 1];
            }
            book->count--;
            return 0;
        }
    }

    return -1;  /* Not found */
}

/**
 * Search for contacts whose name contains the query substring (using strstr).
 * Up to max_results matches are copied into the caller-provided results array.
 * Returns the total number of matches (even if it exceeds max_results).
 */
int contact_book_search(const ContactBook *book, const char *query,
                        Contact *results, int max_results)
{
    if (!book || !query) {
        fprintf(stderr, "contact_book_search: NULL argument\n");
        return 0;
    }

    int found = 0;
    for (int i = 0; i < book->count; i++) {
        if (strstr(book->contacts[i].name, query) != NULL) {
            if (results && found < max_results) {
                results[found] = book->contacts[i];
            }
            found++;
        }
    }

    return found;
}

/**
 * Find the first contact with the given name and overwrite all its fields
 * with values from new_contact.
 * Returns 0 on success, -1 if the contact is not found.
 */
int contact_book_modify(ContactBook *book, const char *name,
                        const Contact *new_contact)
{
    if (!book || !name || !new_contact) {
        fprintf(stderr, "contact_book_modify: NULL argument\n");
        return -1;
    }

    for (int i = 0; i < book->count; i++) {
        if (strcmp(book->contacts[i].name, name) == 0) {
            book->contacts[i] = *new_contact;
            return 0;
        }
    }

    return -1;  /* Not found */
}

/**
 * Print every contact in a formatted, aligned table.
 * If the book is empty, print a notice instead.
 */
void contact_book_list(const ContactBook *book)
{
    if (!book) {
        fprintf(stderr, "contact_book_list: NULL argument\n");
        return;
    }

    if (book->count == 0) {
        printf("  (no contacts)\n");
        return;
    }

    printf("  %-4s %-20s %-15s %-25s %-30s\n",
           "No.", "Name", "Phone", "Email", "Address");
    printf("  %-4s %-20s %-15s %-25s %-30s\n",
           "----", "--------------------", "---------------",
           "-------------------------", "------------------------------");

    for (int i = 0; i < book->count; i++) {
        printf("  %-4d %-20s %-15s %-25s %-30s\n",
               i + 1,
               book->contacts[i].name,
               book->contacts[i].phone,
               book->contacts[i].email,
               book->contacts[i].address);
    }

    printf("\n  Total: %d contact(s)\n", book->count);
}

/* ======================== Persistence ==================================== */

/**
 * Binary file format:
 *   [int count]                       -- number of contacts
 *   [Contact] * count                 -- raw Contact structs
 *
 * Save writes the current count followed by the contact array.
 * Returns 0 on success, -1 on any I/O error.
 */
int contact_book_save(const ContactBook *book, const char *filename)
{
    if (!book || !filename) {
        fprintf(stderr, "contact_book_save: NULL argument\n");
        return -1;
    }

    FILE *fp = fopen(filename, "wb");
    if (!fp) {
        perror("contact_book_save: fopen");
        return -1;
    }

    /* Write the contact count */
    if (fwrite(&book->count, sizeof(int), 1, fp) != 1) {
        perror("contact_book_save: fwrite count");
        fclose(fp);
        return -1;
    }

    /* Write all contact records */
    if (book->count > 0) {
        size_t written = fwrite(book->contacts, sizeof(Contact),
                                (size_t)book->count, fp);
        if ((int)written != book->count) {
            perror("contact_book_save: fwrite contacts");
            fclose(fp);
            return -1;
        }
    }

    fclose(fp);
    return 0;
}

/**
 * Load contacts from a binary file produced by contact_book_save().
 * Any existing data in the book is freed first.
 * Returns 0 on success, -1 on I/O error or file corruption.
 */
int contact_book_load(ContactBook *book, const char *filename)
{
    if (!book || !filename) {
        fprintf(stderr, "contact_book_load: NULL argument\n");
        return -1;
    }

    FILE *fp = fopen(filename, "rb");
    if (!fp) {
        /* Not an error if the file simply doesn't exist yet */
        if (errno == ENOENT) {
            return -1;
        }
        perror("contact_book_load: fopen");
        return -1;
    }

    /* Read the stored contact count */
    int count = 0;
    if (fread(&count, sizeof(int), 1, fp) != 1) {
        perror("contact_book_load: fread count");
        fclose(fp);
        return -1;
    }

    /* Sanity check */
    if (count < 0) {
        fprintf(stderr, "contact_book_load: corrupt file (negative count)\n");
        fclose(fp);
        return -1;
    }

    /* Free any existing data and re-initialize */
    contact_book_destroy(book);

    int capacity = (count > 0) ? count : INITIAL_CAPACITY;
    if (contact_book_init(book, capacity) != 0) {
        fclose(fp);
        return -1;
    }

    /* Read all contact records */
    if (count > 0) {
        size_t nread = fread(book->contacts, sizeof(Contact),
                             (size_t)count, fp);
        if ((int)nread != count) {
            perror("contact_book_load: fread contacts");
            fclose(fp);
            contact_book_destroy(book);
            return -1;
        }
    }

    book->count = count;
    fclose(fp);
    return 0;
}
