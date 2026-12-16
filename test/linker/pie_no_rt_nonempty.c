static int data = 37;
int *volatile ptr = &data;
int main(void) { return *ptr; }
