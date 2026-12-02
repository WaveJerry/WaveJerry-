#include <stdio.h>
typedef struct{
    char name[30];
}Student;

int main(){
    char* p;
    Student st1={"Claude Debussy"};
    puts(st1.name);
    fgets(st1.name,sizeof(st1.name),stdin);
    for(p=st1.name;*p!='\0' && *p!='\n';p++){
        printf("%c",*p);
    }
    return 0;
}
