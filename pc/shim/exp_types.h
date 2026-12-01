/* The one table of exporter types (B3). boot.c lists every exporter once, as an ExpType row; this module is the only place that walks the
   list: the boot-time settings.ini keys (export_models = all ...), the Studio's export of the game's data (--export-all),
   the atexit shutdown. Adding an exporter is one row in the table, plus its own module; nothing else names it.
   No SDL and no game: the rows' functions are the exporters' own. */
#ifndef EXP_TYPES_H
#define EXP_TYPES_H

typedef struct ExpType {
    const char *key;  /* settings.ini [data] key, "export_models" */
    const char *name; /* the step's name in the System tab's row ("Models"): "Models 3/14" */
    const char *note; /* the comment a save writes above the key: lines starting "; ", each ended by "\n" */
    const char *dflt; /* the value when the key is absent: NULL = nothing is exported at start; "off" is always nothing */
    /* the exporter's own setup: hands it the data folder (NULL: none; the setup must then leave it unusable) and the disc readers. NULL ok. */
    void (*setup)(const char *dataDir);
    /* the synchronous run of the settings.ini value: "all" or the exporter's own item words. Required. */
    int (*run)(const char *spec);
    /* called once after the settings.ini run (frees what only the run needed). NULL ok. */
    void (*after)(void);
    /* The on-demand job (all NULL together for an exporter that only runs at start): start queues spec ("all") on a worker thread, `force`
       rebuilds what is up to date; the row passes 0. Returns >0 queued, else nothing started. */
    int (*start)(const char *spec, int force);
    int (*pump)(unsigned budgetMs); /* one slice per frame: 1 while work remains */
    int (*active)(void);            /* 1 while the job runs */
    void (*counts)(int *done, int *failed, int *total);
    const char *(*status)(void); /* "Exporting 12/248", "Done (248)" */
    void (*shutdown)(void);      /* stops and joins the worker; run at exit */
    /* 1: a readable copy for modders and the Studio that the game does not read to play. At the game's own start its default is "off" (a settings.ini
       line still wins); --export-all and the Studio's first export run it with its default. */
    int modOnly;
} ExpType;

/* Registers the table (the order is the order the row runs them in; it must outlive the program). NULL, 0 unregisters. */
void expTypesSet(const ExpType *types, int count);
int expTypeCount(void);
const ExpType *expTypeAt(int i);
/* The type has an on-demand job (a step of the modding export job) */
int expTypeIsJob(const ExpType *t);
/* How many types have one: the row exists only when this is above 0 */
int expTypesJobCount(void);

/* The game's own start (not --export-all): a modOnly type without a settings.ini line does not run. Set before expTypesRunSettings. */
void expTypesSetGameStart(int on);

/* Before the window opens: registers each key's comment with the settings file, runs every setup and arms the shutdown at exit. */
void expTypesSetup(const char *dataDir);
/* Runs the types whose settings.ini line is present (or that have a default), in table order, then their `after` hooks. No data folder: nothing. */
void expTypesRunSettings(const char *dataDir);


/* `boot <disc> --export-all`: with progress enabled every step (the stage data, each exporter that runs at start, each on-demand job) prints one
   stdout line "export: <n>/<total> <label>" as it begins; the Studio's first-open panel reads them. Enable it before the first step. */
void expProgressEnable(void);
void expProgressStep(const char *label);
/* The same count without the stdout lines (a start with a window: the first-run screen, shim/first_run.h): total steps are known from here on. */
void expProgressArm(int stageData); /* stageData 0: the start does not run the stage data step, so it is not counted */
/* Called at the start of each step with (n, total, label); NULL removes it. Works with either of the two calls above. */
typedef void (*ExpStepFn)(int n, int total, const char *label);
void expProgressSetHook(ExpStepFn fn);

#endif
