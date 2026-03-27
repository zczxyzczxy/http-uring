# Developer Notes

## Overview

Throughout this codebase we stick to a style in our error handling, code formatting and naming to try and make the developers job the easiest possible.

Each C module is small, and it defines what public functionality it relies on, what public functionality it exposes, and what private functionality it implements. We make this explicit to read at first glance of just the header of the C file.

Going deeper into the C file, each function is preferred to be small and simplistic where possible, prioritising either a large monolithic function, or a small helper function, the in-between functions that seem to either do too much or too little are ignored.

## Error Management

We handle errors split into two categories, three counting success.
```c
#define RUN_STATUS_OK 0
#define RUN_STATUS_ERR 1
#define RUN_STATUS_FATAL -1
```

In the case of an error, you have normally just passed incorrect parameters, this is very much user failure and it is a pure failure, meaning side effected functions can still be called inside the error paths.

In the case of a fatal, you have hit an unrecoverable wall, a fatal is normally given when os level functionality is not working. The function who caused the fatal will try a last ditch attempt to contact stderr ignoring return value. The correct path on a fatal is to just destroy everything in the program, technically this is not even needed as the same functionality could just be gotten by exiting but we like to stick to good practices and cleanup after ourselves regardless, so we unwrap the call loop and destroy all initialized and created etc... to get back to the main and exit with -1.

To help you in error handling and reporting we provide the following functionality.

```c
RUN(func(...)); // Will branch to _error on RUN_STATUS_ERROR and _fatal on RUN_STATUS_FATAL setting _return accordingly.
EXIT(x); // set _return to x and jump to _error. 
RAISE(); // Will set _return to RUN_STATUS_ERROR and branch to _error.
RAISEL(""); // Same as above but will also write the message with LOG_ERROR.
BAIL(""); // Attmept writing to stderr, set _return to RUN_STATUS_FATAL, branch to _fatal.
```

An example of this in action could be.
```c
int main() {
  int _return = 0;
  foo_t foo; foo_init(&f);

  //
  // Create foo with 1024 bytes.
  //
  RUN(foo_create(&f, 1024));

_error:
  if (IS_RUN_STATUS_ERROR(_return)) {
    printf("ERROR ALARM, ERROR ALARM\n");
  }

  printf("Program Exiting...\n");
_fatal:
  foo_destroy(&f); 
  return _return;
}
```

## Style

### Naming

We use snake_case and SCREAMING_SNAKE_CASE only.

snake_case for types, functions, globals, private functions, private globals, and variable names.

SCREAMING_SNAKE_CASE for macros.

One note, is that globals and types have a slightly different naming scheme.

A private global must be prefixed with `g_` and a public global with `G_`, if you are defining a global to be thread specific then you should define `gt_` or `Gt_`.

A type must be suffixed with `_t` and any structure type must have its `struct type` be without the `_t` and existent.
```c
struct foo { // so a user can use `struct foo`
};
typedef struct foo foo_t; // `foo_t` is what we personally prefer
```

Any type that you can access members from must have a unsuffifixed structure type.

### Module

Each file/module starts with a consistent header.

```c
#include "foo"
typedef struct foo foo_t;

// Imports
extern int G_namespace_imported_global;
extern void namespace_imported_function(foo_t ba);

// Public Globales
int G_namespace_public_global = 0;

// Public Functions
int namespace_public_function();

// Private Globals
static int g_private_global = 0;

// Private Function
static int prviate_function();

// Implementation

...
```

On any section where you do nothing leave a `// None` underneath like so.

```c
// Imports
// None
```

Everything the file uses and everything the file defines must be up at the top, this allows us to work from a single file then having to check signature against a header file, but also, allows us to track dependencies incredibly well and not fall into a use before declared issue.

When implementing the functions, you should try to implement from top downwards, that means if you have a function A that calls to B, you should define function A then function B afterwards, so someone can read the code cleanly and then read deeper to understand how the helpers are implemented.

Each module should be dedicated to a single task.

### Function Block

A functions body is determined by its return type, functions can either return any(but int) or int, any function that returns int is fallible, (a function that wants to return a 32 bit integer with no fallible operation should return a in32_t instead), and you should always run that function in a safe manner. (i.e. a RUN macro `RUN(func(...))`)

Here is an example of some common function blocks.
```c
void foo_init(foo_t *);
void foo_destroy(foo_t *);
int foo_create(foo_t *, size_t bar);
foo_t foo_new();
```

```c
int foo_create(foo_t *, size_t bar) {
  int _return = 0; // <- this is used in macros, the value return will be set to.

  RUN(fallibale_allocate(&foo->allocated, bar));

_error: // Side-Effected Destruction allowed
_fatal: // Only Pure Destruction
  return _return;
}
```

As you can see from our naming, depending on what the structure is you can name its functions differently.

Any complex structure that can fail on creation must have a `_init` function before hand, this is so we can garuntee that the structure can be destroyed regardless of weather it has been created yet to not cause side effects on invalid memory. The average usage looks like this.

Any complex structure that does not need to be destroyed, i.e., creating can fail, but destruction will do nothing, in this case you should have the function `_build`. This shows you are building something internally, but you are not creating anything, thus you don't need to destroy anything.

```c
int main() {
  int _return = 0;
  foo_t f; foo_init(&f);

  //
  // Fallible Create
  //
  RUN(foo_create(&f, 1024));

_error: // Side-Effected Destruction allowed
_fatal: // Only Pure Destruction
  foo_destroy(&f);
  return _return;
}
```

You can also probably work out that we expect all local variables of the scope to be defined at the scopes beginning. This is something you must stick to.

Any comments inside functions must be of
```
//
// comment
//
```

We do this to separate the comment code cleanly from its implementation and make it stand out more, its a personal styling choice.

Final note on _error and _exit.

An error path will allow you to log, print, even allocate on exiting, this is our path where we just hit an unrecoverable error which we still have to exit on but is not because a side effected function failed outside of our control. _fatal paths are normally reserved for OS level failures, like mmap, write, read, and so on. We can do literally nothing here, we are powerless to the OS overlord and have no choice but to assume the entire environment is faulty and stop all side effected actions. Just make it back to the main function to return and let libc call the last system call to get us out (exit).

An error path may just be something like, the username and password passed through configuration didn't work, or maybe, faulty user input. You could try to recover from this section still as nothing has technically went wrong, just maybe arguments were mistaken.

A function will return either RUN_STATUS_OK, RUN_STATUS_ERR, RUN_STATUS_FATAL, which allows you to branch accordingly, it is more recommended to just use the RUN macro that will do the if statements for you.

## Header

We personally believe that all libraries and programs should generally only have a single header, we put the global macros first, then the global types, that have to be used among the modules. We also put all function signatures there, partly so that they can be used by people including this library as this library does not stipulate that you have to declarae your dependencies from foreign libraries, but also because we can verify function extern signatures are not copied wrong or outdated amongst modules. Compile time errors are important.

## Safety

TODO

## Optimization

### Allocation

This is a never do hidden allocations, and never use malloc. If you want to allocate you should be allocated pages of memory through mmap. You should be thinking about why the allocation is important, try to get around it any other way, and if all else is useless, then attempt to ensure the allocation is at least static to the program.

Any program that has to allocate more and more as it runs is a bad program, sometimes there is no choice, but we want all our developers to not take this lightly.


