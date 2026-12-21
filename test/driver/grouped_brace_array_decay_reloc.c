/* Public symbols let the raw ELF test check exactly which array every
 * relocation names, independently of section and symbol ordering. */
int target_array[4];
int *grouped_ptrs[] = {(target_array), ((target_array)), (int *)(target_array),
                       ((int *)target_array), (target_array + 1)};
char *scaled_ptrs[] = {(char *)(target_array + 1), ((char *)target_array) + 1};
