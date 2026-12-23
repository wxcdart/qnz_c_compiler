/* The anonymous record itself and each live pointer leaf need a reloc. */
struct Leaf { const char *text; };
struct Root { struct Leaf *leaf; const char *plain; int value; float weight; };

static const struct Leaf *simple = &(struct Leaf){ "plain" };
static const struct Root *root = &(struct Root){
    .weight = 1.5f,
    .value = 42,
    .plain = "abc",
    .leaf = &(struct Leaf){ &"offset"[2] },
};

int main(void) {
    if (!simple || !simple->text || simple->text[0] != 'p') return 1;
    if (!root || !root->plain || root->plain[2] != 'c') return 2;
    if (!root->leaf || !root->leaf->text || root->leaf->text[0] != 'f') return 3;
    return root->value != 42 || root->weight != 1.5f;
}
