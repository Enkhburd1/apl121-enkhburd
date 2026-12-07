#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>

#define LIMIT 500
#define FILE_NAME "data/parking.tsv"

typedef struct {
    char plate[32], date[11];
    int entry, exit;
} Visit;

static int fee(int minutes);
static int read_line(const char *prompt, char *out, size_t size);
static int valid_date(const char *date);
static int clock_minutes(const char *text);
static int find_active(const Visit records[], int count, const char *plate);
static void check_in(Visit records[], int *count);
static void check_out(Visit records[], int count);
static void show(const Visit *v);
static void list(const Visit records[], int count, int choice);
static long daily_total(const Visit records[], int count, const char *date);
static int load(Visit records[], int *count);
static int save(const Visit records[], int count);

int main(void) {
    Visit records[LIMIT];
    int count = 0;
    char command[16];
    if (!load(records, &count)) { puts("Cannot read parking data."); return 1; }
    for (;;) {
        puts("1 Check in | 2 Check out | 3 Active | 4 Search plate | 5 Sort by plate | 6 Daily revenue | 0 Save and exit");
        int ok = read_line("> ", command, sizeof command);
        if (ok == 0 || (ok == 1 && strcmp(command, "0") == 0)) break;
        if (ok < 0 || strlen(command) != 1) { puts("Invalid choice."); continue; }
        switch (command[0]) {
            case '1': check_in(records, &count); break;
            case '2': check_out(records, count); break;
            case '3': case '4': case '5': case '6': list(records, count, command[0]); break;
            default: puts("Invalid choice.");
        }
    }
    if (!save(records, count)) { puts("Save failed. Check the data directory."); return 1; }
    puts("Saved.");
    return 0;
}

static int fee(int minutes) {
    if (minutes <= 30) return 0;
    if (minutes <= 60) return 1000;
    if (minutes <= 180) return 3000;
    if (minutes <= 480) return 6000;
    return 10000;
}

static int read_line(const char *prompt, char *out, size_t size) {
    fputs(prompt, stdout);
    fflush(stdout);
    if (!fgets(out, (int)size, stdin)) return 0;
    size_t end = strcspn(out, "\r\n");
    if (!out[end] && !feof(stdin)) {
        int ch = getchar();
        if (ch != '\n' && ch != EOF) {
            while ((ch = getchar()) != '\n' && ch != EOF) {}
            puts("Input too long.");
            return -1;
        }
    }
    out[end] = 0;
    return 1;
}

static int digits(const char *s, int n) {
    int value = 0;
    for (int i = 0; i < n; i++) {
        if (!isdigit((unsigned char)s[i])) return -1;
        value = value * 10 + s[i] - '0';
    }
    return value;
}

static int valid_date(const char *s) {
    if (strlen(s) != 10 || s[4] != '-' || s[7] != '-') return 0;
    int year = digits(s,4), month = digits(s+5,2), day = digits(s+8,2);
    int days[] = {0,31,28,31,30,31,30,31,31,30,31,30,31};
    if (year < 1 || month < 1 || month > 12) return 0;
    days[2] += year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    return day >= 1 && day <= days[month];
}

static int clock_minutes(const char *s) {
    if (strlen(s) != 5 || s[2] != ':') return -1;
    int h = digits(s,2), m = digits(s+3,2);
    return h >= 0 && h < 24 && m >= 0 && m < 60 ? h*60+m : -1;
}

static int valid_plate(const char *s) {
    if (!*s || *s == ' ' || s[strlen(s)-1] == ' ') return 0;
    for (; *s; s++) if (iscntrl((unsigned char)*s)) return 0;
    return 1;
}

static int find_active(const Visit records[], int count, const char *plate) {
    for (int i = 0; i < count; i++)
        if (records[i].exit == -1 && !strcmp(records[i].plate, plate)) return i;
    return -1;
}

static void check_in(Visit records[], int *count) {
    Visit v = {.exit = -1};
    char time[16];
    if (*count == LIMIT) { puts("Register full."); return; }
    if (read_line("Plate: ", v.plate,sizeof v.plate)!=1 || !valid_plate(v.plate)) { puts("Invalid plate."); return; }
    if (find_active(records,*count,v.plate)>=0) { puts("Already parked."); return; }
    if (read_line("Date YYYY-MM-DD: ",v.date,sizeof v.date)!=1 || !valid_date(v.date)) { puts("Invalid date."); return; }
    if (read_line("Entry HH:MM: ",time,sizeof time)!=1 || (v.entry=clock_minutes(time))<0) { puts("Invalid time."); return; }
    records[(*count)++] = v;
    puts("Checked in.");
}

static void check_out(Visit records[], int count) {
    char plate[32], time[16];
    if (read_line("Plate: ",plate,sizeof plate)!=1) return;
    int i = find_active(records,count,plate);
    if (i<0) { puts("Not found."); return; }
    if (read_line("Exit HH:MM (same day): ",time,sizeof time)!=1) return;
    int end = clock_minutes(time);
    if (end<=records[i].entry) { puts("Exit must follow entry."); return; }
    records[i].exit=end;
    show(&records[i]);
}

static void show(const Visit *v) {
    printf("%s | %s | %02d:%02d | ",v->plate,v->date,v->entry/60,v->entry%60);
    if (v->exit<0) puts("parked");
    else printf("%02d:%02d | %d MNT\n",v->exit/60,v->exit%60,fee(v->exit-v->entry));
}

/* Each call removes one visit. The empty prefix earns zero revenue. */
static long daily_total(const Visit records[], int count, const char *date) {
    if (!count) return 0;
    const Visit *last = &records[count-1];
    long amount = last->exit>=0 && !strcmp(last->date,date) ? fee(last->exit-last->entry) : 0;
    return amount + daily_total(records,count-1,date);
}

static int by_plate(const void *a, const void *b) {
    const Visit *const *left=a, *const *right=b;
    return strcmp((*left)->plate,(*right)->plate);
}

static void list(const Visit records[], int count, int choice) {
    char key[32];
    if (choice=='6') {
        if (read_line("Date YYYY-MM-DD: ",key,sizeof key)!=1 || !valid_date(key)) puts("Invalid date.");
        else printf("Revenue: %ld MNT\n",daily_total(records,count,key));
        return;
    }
    if (choice=='4' && read_line("Plate: ",key,sizeof key)!=1) return;
    const Visit *view[LIMIT];
    int size=0;
    for (int i=0;i<count;i++) {
        if (choice=='3' && records[i].exit>=0) continue;
        if (choice=='4' && strcmp(records[i].plate,key)) continue;
        view[size++]=&records[i];
    }
    if (choice=='5') qsort(view,(size_t)size,sizeof *view,by_plate);
    if (!size) puts("Not found.");
    for (int i=0;i<size;i++) show(view[i]);
}

static int load(Visit records[], int *count) {
    FILE *f=fopen(FILE_NAME,"r");
    if (!f) return errno==ENOENT;
    char row[128];
    int ok=1;
    while (fgets(row,sizeof row,f)) {
        Visit v;
        char extra;
        if (*count>=LIMIT || sscanf(row,"%31[^\t]\t%10s %4d %4d %c",v.plate,v.date,&v.entry,&v.exit,&extra)!=4 ||
            !valid_plate(v.plate) || !valid_date(v.date) || v.entry<0 || v.entry>=1440 ||
            (v.exit!=-1 && (v.exit<=v.entry || v.exit>=1440))) { ok=0; break; }
        records[(*count)++]=v;
    }
    if (ferror(f)) ok=0;
    fclose(f);
    return ok;
}

static int save(const Visit records[], int count) {
    const char *tmp=FILE_NAME ".tmp";
    FILE *f=fopen(tmp,"w");
    if (!f) return 0;
    int ok=1;
    for (int i=0;i<count;i++) {
        const Visit *v=&records[i];
        if (fprintf(f,"%s\t%s\t%d\t%d\n",v->plate,v->date,v->entry,v->exit)<0) { ok=0; break; }
    }
    if (fclose(f)!=0) ok=0;
    if (ok && rename(tmp,FILE_NAME)==0) return 1;
    remove(tmp);
    return 0;
}
