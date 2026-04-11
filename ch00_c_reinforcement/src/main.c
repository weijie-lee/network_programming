/**
 * @file main.c
 * @brief Interactive menu-driven CLI for the contact book.
 *
 * Presents a numbered menu, reads user choices, and dispatches to the
 * appropriate contact_book_*() functions.  Automatically loads existing
 * contacts on startup and saves them on exit.
 */

#include "contact.h"

/* ----------------------------- Helpers ----------------------------------- */

/**
 * Read a line from stdin into buf (max bufsize-1 chars).
 * Strips the trailing newline if present.
 * Handles buffer overflow by consuming leftover characters.
 */
static void read_line(const char *prompt, char *buf, int bufsize)
{
    printf("%s", prompt);
    fflush(stdout);

    if (!fgets(buf, bufsize, stdin)) {
        buf[0] = '\0';
        return;
    }

    /* Strip trailing newline */
    size_t len = strlen(buf);
    if (len > 0 && buf[len - 1] == '\n') {
        buf[len - 1] = '\0';
    } else {
        /* Input was longer than the buffer — drain the rest of the line */
        int ch;
        while ((ch = getchar()) != '\n' && ch != EOF)
            ;
    }
}

/**
 * Read a Contact from interactive stdin prompts.
 */
static void read_contact(Contact *c)
{
    read_line("  Name    : ", c->name,    NAME_MAX_LEN);
    read_line("  Phone   : ", c->phone,   PHONE_MAX_LEN);
    read_line("  Email   : ", c->email,   EMAIL_MAX_LEN);
    read_line("  Address : ", c->address, ADDRESS_MAX_LEN);
}

/**
 * Print a single contact in a human-readable block.
 */
static void print_contact(const Contact *c, int index)
{
    printf("  [%d] Name: %s | Phone: %s | Email: %s | Address: %s\n",
           index, c->name, c->phone, c->email, c->address);
}

/* ----------------------------- Menu Handlers ----------------------------- */

static void handle_add(ContactBook *book)
{
    printf("\n--- Add Contact ---\n");
    Contact c;
    read_contact(&c);

    if (contact_book_add(book, &c) == 0) {
        printf("  => Contact added successfully.\n");
    } else {
        printf("  => Failed to add contact.\n");
    }
}

static void handle_delete(ContactBook *book)
{
    printf("\n--- Delete Contact ---\n");
    char name[NAME_MAX_LEN];
    read_line("  Enter name to delete: ", name, NAME_MAX_LEN);

    if (contact_book_delete(book, name) == 0) {
        printf("  => Contact '%s' deleted.\n", name);
    } else {
        printf("  => Contact '%s' not found.\n", name);
    }
}

static void handle_search(const ContactBook *book)
{
    printf("\n--- Search Contacts ---\n");
    char query[NAME_MAX_LEN];
    read_line("  Enter search query: ", query, NAME_MAX_LEN);

    Contact results[64];
    int found = contact_book_search(book, query, results, 64);

    if (found == 0) {
        printf("  No contacts matching '%s'.\n", query);
    } else {
        printf("  Found %d contact(s):\n", found);
        int show = (found < 64) ? found : 64;
        for (int i = 0; i < show; i++) {
            print_contact(&results[i], i + 1);
        }
    }
}

static void handle_modify(ContactBook *book)
{
    printf("\n--- Modify Contact ---\n");
    char name[NAME_MAX_LEN];
    read_line("  Enter name of contact to modify: ", name, NAME_MAX_LEN);

    /* Check existence first */
    Contact tmp;
    if (contact_book_search(book, name, &tmp, 1) == 0) {
        printf("  => Contact '%s' not found.\n", name);
        return;
    }

    printf("  Enter new details (leave fields as desired):\n");
    Contact new_c;
    read_contact(&new_c);

    if (contact_book_modify(book, name, &new_c) == 0) {
        printf("  => Contact modified successfully.\n");
    } else {
        printf("  => Failed to modify contact.\n");
    }
}

static void handle_list(const ContactBook *book)
{
    printf("\n--- All Contacts ---\n");
    contact_book_list(book);
}

static void handle_save(const ContactBook *book)
{
    printf("\n--- Save ---\n");
    if (contact_book_save(book, SAVE_FILE) == 0) {
        printf("  => Saved %d contact(s) to '%s'.\n",
               book->count, SAVE_FILE);
    } else {
        printf("  => Failed to save contacts.\n");
    }
}

static void handle_load(ContactBook *book)
{
    printf("\n--- Load ---\n");
    if (contact_book_load(book, SAVE_FILE) == 0) {
        printf("  => Loaded %d contact(s) from '%s'.\n",
               book->count, SAVE_FILE);
    } else {
        printf("  => Failed to load contacts (file may not exist).\n");
    }
}

/* ----------------------------- Main Loop --------------------------------- */

static void print_menu(void)
{
    printf("\n");
    printf("========================================\n");
    printf("       Contact Book (命令行通讯录)       \n");
    printf("========================================\n");
    printf("  1. Add Contact\n");
    printf("  2. Delete Contact\n");
    printf("  3. Search Contacts\n");
    printf("  4. Modify Contact\n");
    printf("  5. List All Contacts\n");
    printf("  6. Save to File\n");
    printf("  7. Load from File\n");
    printf("  0. Exit\n");
    printf("========================================\n");
}

int main(void)
{
    ContactBook book;
    if (contact_book_init(&book, INITIAL_CAPACITY) != 0) {
        fprintf(stderr, "Fatal: could not initialize contact book.\n");
        return 1;
    }

    /* Auto-load on startup if the save file exists */
    if (contact_book_load(&book, SAVE_FILE) == 0) {
        printf("Auto-loaded %d contact(s) from '%s'.\n",
               book.count, SAVE_FILE);
    }

    char choice[16];
    int  running = 1;

    while (running) {
        print_menu();
        read_line("Your choice: ", choice, sizeof(choice));

        switch (choice[0]) {
            case '1': handle_add(&book);          break;
            case '2': handle_delete(&book);       break;
            case '3': handle_search(&book);       break;
            case '4': handle_modify(&book);       break;
            case '5': handle_list(&book);         break;
            case '6': handle_save(&book);         break;
            case '7': handle_load(&book);         break;
            case '0':
                /* Auto-save on exit */
                if (contact_book_save(&book, SAVE_FILE) == 0) {
                    printf("Auto-saved %d contact(s) to '%s'.\n",
                           book.count, SAVE_FILE);
                }
                running = 0;
                break;
            default:
                printf("  Invalid choice. Please enter 0-7.\n");
                break;
        }
    }

    contact_book_destroy(&book);
    printf("Goodbye!\n");
    return 0;
}
