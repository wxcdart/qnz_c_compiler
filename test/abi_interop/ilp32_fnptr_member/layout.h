#ifndef FN_PTR_MEMBER_LAYOUT_H
#define FN_PTR_MEMBER_LAYOUT_H

typedef int (*Callback)(int);
struct Direct { int (*call)(int); unsigned tag; };
struct Alias { Callback call; unsigned tag; };

extern struct Direct direct;
extern struct Alias alias;
int target(int value);
unsigned direct_size(void);
unsigned direct_tag_offset(void);

#endif
