/**
 * @file contact.h
 * @brief Header file for the command-line contact book (capstone project).
 *
 * Defines the Contact and ContactBook data structures and declares all
 * public API functions for managing contacts.
 */

#ifndef CONTACT_H
#define CONTACT_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ----------------------------- Constants --------------------------------- */

#define NAME_MAX_LEN    64
#define PHONE_MAX_LEN   20
#define EMAIL_MAX_LEN   64
#define ADDRESS_MAX_LEN 128

#define INITIAL_CAPACITY 8      /* Starting capacity for the contact array   */
#define SAVE_FILE        "contacts.dat" /* Default binary persistence file   */

/* ----------------------------- Data Types -------------------------------- */

/**
 * @brief Represents a single contact entry.
 */
typedef struct {
    char name[NAME_MAX_LEN];
    char phone[PHONE_MAX_LEN];
    char email[EMAIL_MAX_LEN];
    char address[ADDRESS_MAX_LEN];
} Contact;

/**
 * @brief Dynamic array that holds all contacts.
 *
 * @field contacts  Pointer to heap-allocated array of Contact structs.
 * @field count     Number of contacts currently stored.
 * @field capacity  Total allocated slots (doubles on overflow).
 */
typedef struct {
    Contact *contacts;
    int      count;
    int      capacity;
} ContactBook;

/* ----------------------------- Function Prototypes ----------------------- */

/**
 * @brief Initialize a ContactBook with a given initial capacity.
 * @param book     Pointer to the ContactBook to initialize.
 * @param capacity Initial number of slots to allocate.
 * @return 0 on success, -1 on allocation failure.
 */
int  contact_book_init(ContactBook *book, int capacity);

/**
 * @brief Free all heap memory owned by the ContactBook.
 * @param book Pointer to the ContactBook to destroy.
 */
void contact_book_destroy(ContactBook *book);

/**
 * @brief Add a new contact.  Auto-grows the internal array if needed.
 * @param book    Pointer to the ContactBook.
 * @param contact Pointer to the Contact to copy in.
 * @return 0 on success, -1 on allocation failure.
 */
int  contact_book_add(ContactBook *book, const Contact *contact);

/**
 * @brief Delete a contact by exact name match.
 * @param book Pointer to the ContactBook.
 * @param name Name of the contact to remove.
 * @return 0 on success, -1 if not found.
 */
int  contact_book_delete(ContactBook *book, const char *name);

/**
 * @brief Search for contacts whose name contains the query (partial match).
 * @param book    Pointer to the ContactBook.
 * @param query   Substring to search for.
 * @param results Output array (caller-allocated) to receive matching contacts.
 * @param max_results Maximum number of results to store.
 * @return Number of matches found (may exceed max_results; only max_results stored).
 */
int  contact_book_search(const ContactBook *book, const char *query,
                         Contact *results, int max_results);

/**
 * @brief Modify an existing contact identified by name.
 * @param book        Pointer to the ContactBook.
 * @param name        Name of the contact to modify.
 * @param new_contact Pointer to a Contact holding the new field values.
 * @return 0 on success, -1 if not found.
 */
int  contact_book_modify(ContactBook *book, const char *name,
                         const Contact *new_contact);

/**
 * @brief Print all contacts in a formatted table to stdout.
 * @param book Pointer to the ContactBook.
 */
void contact_book_list(const ContactBook *book);

/**
 * @brief Save the entire contact book to a binary file.
 * @param book     Pointer to the ContactBook.
 * @param filename Path of the output file.
 * @return 0 on success, -1 on I/O error.
 */
int  contact_book_save(const ContactBook *book, const char *filename);

/**
 * @brief Load a contact book from a binary file, replacing current contents.
 * @param book     Pointer to the ContactBook (will be re-initialized).
 * @param filename Path of the input file.
 * @return 0 on success, -1 on I/O error or corrupt data.
 */
int  contact_book_load(ContactBook *book, const char *filename);

#endif /* CONTACT_H */
