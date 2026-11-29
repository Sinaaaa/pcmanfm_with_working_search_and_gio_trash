/*
 *      undo.c - a short history of moves, trashings and renames for Ctrl+Z
 *
 *      Only the simple cases are undone: items that were moved, trashed or
 *      renamed completely and cleanly, and are still where the operation put
 *      them. Everything else (the original folder is gone, something with the
 *      old name exists again, the operation was cancelled halfway, a name
 *      conflict came up, ...) is reported with an error message and nothing is
 *      changed. Copying is not handled, and the history is kept for the
 *      current run of the program only.
 *
 *      This program is free software; you can redistribute it and/or modify
 *      it under the terms of the GNU General Public License as published by
 *      the Free Software Foundation; either version 2 of the License, or
 *      (at your option) any later version.
 */

#ifdef HAVE_CONFIG_H
# include <config.h>
#endif

#include "undo.h"

#include <glib/gi18n.h>
#include <glib/gstdio.h>
#include <string.h>

#define UNDO_MAX        10 /* how many operations are remembered */
#define UNDO_BAD_KEY    "fm-undo-bad"
#define TRASH_FULL_SCAN 20 /* from this many items on the trash info is read in one go */

typedef enum
{
    UNDO_MOVE,
    UNDO_TRASH,
    UNDO_RENAME
} UndoType;

typedef struct
{
    UndoType type;
    GPtrArray* from; /* GFile*: where the items were (a rename: the old name) */
    GPtrArray* to;   /* GFile*: where they are now (trash: the file in the trash can) */
    GPtrArray* info; /* char*: the .trashinfo files (trashed items only) */
    char* problem;   /* if set, this can't be undone, and that is why */
} UndoEntry;

static GQueue history = G_QUEUE_INIT; /* newest first */

static UndoEntry* entry_new(UndoType type)
{
    UndoEntry* e = g_new0(UndoEntry, 1);

    e->type = type;
    e->from = g_ptr_array_new_with_free_func(g_object_unref);
    e->to = g_ptr_array_new_with_free_func(g_object_unref);
    e->info = g_ptr_array_new_with_free_func(g_free);
    return e;
}

static void entry_free(UndoEntry* e)
{
    g_ptr_array_free(e->from, TRUE);
    g_ptr_array_free(e->to, TRUE);
    g_ptr_array_free(e->info, TRUE);
    g_free(e->problem);
    g_free(e);
}

static void history_push(UndoEntry* e)
{
    g_queue_push_head(&history, e);
    while (g_queue_get_length(&history) > UNDO_MAX)
        entry_free(g_queue_pop_tail(&history));
}

/* ---- helpers ---- */

static gboolean file_present(GFile* f)
{
    GFileInfo* info = g_file_query_info(f, G_FILE_ATTRIBUTE_STANDARD_NAME,
                                        G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL, NULL);

    if (info)
        g_object_unref(info);
    return info != NULL;
}

static gboolean dir_present(GFile* f)
{
    GFileInfo* info = g_file_query_info(f, G_FILE_ATTRIBUTE_STANDARD_TYPE,
                                        G_FILE_QUERY_INFO_NONE, NULL, NULL);
    gboolean ok = info && g_file_info_get_file_type(info) == G_FILE_TYPE_DIRECTORY;

    if (info)
        g_object_unref(info);
    return ok;
}

static void show_info(GtkWindow* parent, const char* text)
{
    GtkWidget* dlg = gtk_message_dialog_new(parent, GTK_DIALOG_DESTROY_WITH_PARENT,
                                            GTK_MESSAGE_INFO, GTK_BUTTONS_OK, "%s", text);

    gtk_dialog_run(GTK_DIALOG(dlg));
    gtk_widget_destroy(dlg);
}

/* ---- finding trashed items again (the home trash can only) ---- */

typedef struct
{
    char* name; /* name of the item in Trash/files, also of its .trashinfo */
    char* date;
} TrashItem;

static void trash_item_free(gpointer p)
{
    TrashItem* t = p;

    g_free(t->name);
    g_free(t->date);
    g_free(t);
}

/* reads "Path" and "DeletionDate" of one .trashinfo file; free results with g_free */
static gboolean read_trashinfo(const char* info_file, char** path, char** date)
{
    GKeyFile* kf = g_key_file_new();
    char* raw = NULL;

    *path = *date = NULL;
    if (g_key_file_load_from_file(kf, info_file, G_KEY_FILE_NONE, NULL))
    {
        raw = g_key_file_get_string(kf, "Trash Info", "Path", NULL);
        *date = g_key_file_get_string(kf, "Trash Info", "DeletionDate", NULL);
    }
    g_key_file_free(kf);
    if (raw)
    {
        *path = g_uri_unescape_string(raw, NULL);
        g_free(raw);
    }
    return *path != NULL;
}

static void trash_remember_newest(GHashTable* newest, const char* path, const char* name, const char* date)
{
    TrashItem* old = g_hash_table_lookup(newest, path);

    if (!old || strcmp(date ? date : "", old->date ? old->date : "") > 0)
    {
        TrashItem* t = g_new0(TrashItem, 1);

        t->name = g_strdup(name);
        t->date = g_strdup(date);
        g_hash_table_replace(newest, g_strdup(path), t);
    }
}

/* Finds, for every file in @gfiles, the item that was trashed last from that place:
 * appends the file in the trash can to @to and the .trashinfo path to @info.
 * Returns FALSE if one of them could not be found (home trash can only). */
static gboolean trash_find_all(GList* gfiles, GPtrArray* to, GPtrArray* info)
{
    char* trash = g_build_filename(g_get_user_data_dir(), "Trash", NULL);
    char* info_dir = g_build_filename(trash, "info", NULL);
    char* files_dir = g_build_filename(trash, "files", NULL);
    GHashTable* newest = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, trash_item_free);
    guint n = g_list_length(gfiles);
    gboolean all = TRUE;
    GList* l;

    if (n >= TRASH_FULL_SCAN)
    {
        /* many items: read every info file once */
        GDir* dir = g_dir_open(info_dir, 0, NULL);
        const char* name;

        while (dir && (name = g_dir_read_name(dir)))
        {
            if (g_str_has_suffix(name, ".trashinfo"))
            {
                char *file = g_build_filename(info_dir, name, NULL), *path, *date;

                if (read_trashinfo(file, &path, &date))
                {
                    char* item = g_strndup(name, strlen(name) - strlen(".trashinfo"));

                    trash_remember_newest(newest, path, item, date);
                    g_free(item);
                }
                g_free(path);
                g_free(date);
                g_free(file);
            }
        }
        if (dir)
            g_dir_close(dir);
    }

    for (l = gfiles; l; l = l->next)
    {
        char* orig = g_file_get_path(G_FILE(l->data));
        TrashItem* item = NULL;

        if (orig && n < TRASH_FULL_SCAN)
        {
            /* few items: only look at the info files that can be this one */
            /* a second item with the same name is stored as "name.2.ext" or "name.ext.2"
               (it depends on who trashed it), so only the part before the first dot counts */
            char* base = g_path_get_basename(orig);
            char* dot = strchr(base + (base[0] ? 1 : 0), '.');
            GDir* dir = g_dir_open(info_dir, 0, NULL);
            const char* name;

            if (dot)
                *dot = '\0';
            while (dir && (name = g_dir_read_name(dir)))
            {
                if (g_str_has_suffix(name, ".trashinfo") && g_str_has_prefix(name, base))
                {
                    char *file = g_build_filename(info_dir, name, NULL), *path, *date;

                    if (read_trashinfo(file, &path, &date) && strcmp(path, orig) == 0)
                    {
                        char* it = g_strndup(name, strlen(name) - strlen(".trashinfo"));

                        trash_remember_newest(newest, path, it, date);
                        g_free(it);
                    }
                    g_free(path);
                    g_free(date);
                    g_free(file);
                }
            }
            if (dir)
                g_dir_close(dir);
            g_free(base);
        }
        if (orig)
            item = g_hash_table_lookup(newest, orig);
        if (item)
        {
            char* in_trash = g_build_filename(files_dir, item->name, NULL);
            char* info_name = g_strconcat(item->name, ".trashinfo", NULL);

            g_ptr_array_add(to, g_file_new_for_path(in_trash));
            g_ptr_array_add(info, g_build_filename(info_dir, info_name, NULL));
            g_free(in_trash);
            g_free(info_name);
        }
        else
            all = FALSE;
        g_free(orig);
    }
    g_hash_table_destroy(newest);
    g_free(trash);
    g_free(info_dir);
    g_free(files_dir);
    return all;
}

/* ---- recording ---- */

static void record_trash_files(GList* gfiles, const char* problem)
{
    UndoEntry* e;
    GList* l;

    if (!gfiles)
        return;
    e = entry_new(UNDO_TRASH);
    for (l = gfiles; l; l = l->next)
        g_ptr_array_add(e->from, g_object_ref(l->data));
    if (problem)
        e->problem = g_strdup_printf(_("the operation can't be undone because %s"), problem);
    else if (!trash_find_all(gfiles, e->to, e->info))
        e->problem = g_strdup(_("some of the trashed items can't be found in your trash can any more"
                                " (only the trash can in your home folder is supported)"));
    history_push(e);
}

void fm_undo_record_trash(GList* gfiles)
{
    record_trash_files(gfiles, NULL);
}

static void record_move_job(FmFileOpsJob* job, const char* problem)
{
    GFile* dest;
    UndoEntry* e;
    GList* l;

    if (!job->dest)
        return;
    dest = fm_path_to_gfile(job->dest);
    e = entry_new(UNDO_MOVE);
    for (l = fm_path_list_peek_head_link(job->srcs); l; l = l->next)
    {
        FmPath* src = FM_PATH(l->data);
        GFile* from = fm_path_to_gfile(src);
        GFile* to = g_file_get_child(dest, fm_path_get_basename(src));

        if (g_file_equal(from, to)) /* moved onto itself: nothing happened */
        {
            g_object_unref(from);
            g_object_unref(to);
            continue;
        }
        g_ptr_array_add(e->from, from);
        g_ptr_array_add(e->to, to);
    }
    g_object_unref(dest);
    if (e->from->len == 0)
    {
        entry_free(e);
        return;
    }
    if (problem)
        e->problem = g_strdup_printf(_("the operation can't be undone because %s"), problem);
    history_push(e);
}

static void record_trash_job(FmFileOpsJob* job, const char* problem)
{
    GList *gfiles = NULL, *l;

    for (l = fm_path_list_peek_head_link(job->srcs); l; l = l->next)
        gfiles = g_list_prepend(gfiles, fm_path_to_gfile(FM_PATH(l->data)));
    gfiles = g_list_reverse(gfiles);
    record_trash_files(gfiles, problem);
    g_list_free_full(gfiles, g_object_unref);
}

/* ---- watching libfm's jobs ---- */

/* errors, questions and name conflicts during a job: it is not undone later */
static gboolean hook_job_flag(GSignalInvocationHint* ihint, guint n, const GValue* pv, gpointer data)
{
    GObject* obj = n > 0 ? g_value_get_object(&pv[0]) : NULL;

    if (obj && FM_IS_FILE_OPS_JOB(obj))
        g_object_set_data(obj, UNDO_BAD_KEY, GINT_TO_POINTER(1));
    return TRUE;
}

static gboolean hook_job_finished(GSignalInvocationHint* ihint, guint n, const GValue* pv, gpointer data)
{
    GObject* obj = n > 0 ? g_value_get_object(&pv[0]) : NULL;
    FmFileOpsJob* job;
    const char* problem = NULL;

    if (!obj || !FM_IS_FILE_OPS_JOB(obj))
        return TRUE;
    job = FM_FILE_OPS_JOB(obj);
    if ((job->type != FM_FILE_OP_MOVE && job->type != FM_FILE_OP_TRASH)
        || !job->srcs || fm_path_list_is_empty(job->srcs))
        return TRUE;
    if (fm_job_is_cancelled(FM_JOB(job)))
        problem = _("it was cancelled before it was finished");
    else if (g_object_get_data(obj, UNDO_BAD_KEY))
        problem = _("an error or a name conflict came up while it ran");

    if (job->type == FM_FILE_OP_MOVE)
        record_move_job(job, problem);
    else
        record_trash_job(job, problem);
    return TRUE;
}

void fm_undo_init(void)
{
    static gboolean done = FALSE;
    guint id;

    if (done)
        return;
    done = TRUE;
    id = g_signal_lookup("finished", FM_TYPE_JOB);
    if (id)
        g_signal_add_emission_hook(id, 0, hook_job_finished, NULL, NULL);
    id = g_signal_lookup("error", FM_TYPE_JOB);
    if (id)
        g_signal_add_emission_hook(id, 0, hook_job_flag, NULL, NULL);
    id = g_signal_lookup("ask", FM_TYPE_JOB);
    if (id)
        g_signal_add_emission_hook(id, 0, hook_job_flag, NULL, NULL);
    id = g_signal_lookup("ask-rename", fm_file_ops_job_get_type());
    if (id)
        g_signal_add_emission_hook(id, 0, hook_job_flag, NULL, NULL);
}

/* ---- renaming ---- */

void fm_undo_rename(GtkWindow* parent, FmPath* path)
{
    GFile* gf = fm_path_to_gfile(path);
    char* old_name = g_file_get_basename(gf);
    char* shown = g_filename_display_name(old_name);
    GtkWidget *dlg, *box, *label, *entry;
    GFile* renamed;
    GError* err = NULL;
    const char* new_name;
    const char* dot;

    dlg = gtk_dialog_new_with_buttons(_("Rename"), parent, GTK_DIALOG_DESTROY_WITH_PARENT,
                                      GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL,
                                      GTK_STOCK_OK, GTK_RESPONSE_OK, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
    box = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    gtk_container_set_border_width(GTK_CONTAINER(box), 8);
    label = gtk_label_new(_("Enter a new name:"));
    gtk_misc_set_alignment(GTK_MISC(label), 0.0, 0.5);
    gtk_box_pack_start(GTK_BOX(box), label, FALSE, FALSE, 4);
    entry = gtk_entry_new();
    gtk_entry_set_width_chars(GTK_ENTRY(entry), 40);
    gtk_entry_set_activates_default(GTK_ENTRY(entry), TRUE);
    gtk_entry_set_text(GTK_ENTRY(entry), shown);
    gtk_box_pack_start(GTK_BOX(box), entry, FALSE, FALSE, 4);
    gtk_widget_show_all(dlg);
    /* select the name without its extension */
    dot = strrchr(shown, '.');
    if (dot && dot != shown)
        gtk_editable_select_region(GTK_EDITABLE(entry), 0, g_utf8_pointer_to_offset(shown, dot));
    else
        gtk_editable_select_region(GTK_EDITABLE(entry), 0, -1);

    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK)
    {
        new_name = gtk_entry_get_text(GTK_ENTRY(entry));
        if (new_name[0] && strcmp(new_name, shown) != 0)
        {
            renamed = g_file_set_display_name(gf, new_name, NULL, &err);
            if (renamed)
            {
                UndoEntry* e = entry_new(UNDO_RENAME);

                g_ptr_array_add(e->from, g_object_ref(gf));
                g_ptr_array_add(e->to, renamed);
                history_push(e);
            }
            else
            {
                gtk_widget_hide(dlg);
                fm_show_error(parent, _("Cannot rename"), err->message);
                g_error_free(err);
            }
        }
    }
    gtk_widget_destroy(dlg);
    g_free(shown);
    g_free(old_name);
    g_object_unref(gf);
}

/* ---- undoing ---- */

/* returns NULL if the entry can be undone, else what is wrong (g_free it) */
static char* check_entry(UndoEntry* e)
{
    guint i;

    for (i = 0; i < e->from->len; i++)
    {
        GFile* from = g_ptr_array_index(e->from, i);
        GFile* to = i < e->to->len ? g_ptr_array_index(e->to, i) : NULL;
        GFile* parent = g_file_get_parent(from);
        char* name = NULL;
        char* problem = NULL;

        if (!to)
            problem = g_strdup(_("the item was not found"));
        else if (!file_present(to))
        {
            name = g_file_get_parse_name(to);
            if (e->type == UNDO_TRASH)
                problem = g_strdup_printf(_("%s is not in the trash can any more"), name);
            else
                problem = g_strdup_printf(_("%s is not where it was put any more"), name);
        }
        else if (file_present(from))
        {
            name = g_file_get_parse_name(from);
            problem = g_strdup_printf(_("%s exists again (undoing would overwrite it)"), name);
        }
        else if (!parent || !dir_present(parent))
        {
            name = parent ? g_file_get_parse_name(parent) : g_strdup("?");
            problem = g_strdup_printf(_("the folder %s does not exist any more"), name);
        }
        g_free(name);
        if (parent)
            g_object_unref(parent);
        if (problem)
            return problem;
    }
    return NULL;
}

/* returns NULL on success, else what went wrong (g_free it) */
static char* run_entry(UndoEntry* e)
{
    guint i;

    for (i = 0; i < e->from->len; i++)
    {
        GFile* from = g_ptr_array_index(e->from, i);
        GFile* to = g_ptr_array_index(e->to, i);
        GError* err = NULL;

        /* no copying: if it can't simply be moved back, it is not undone */
        if (!g_file_move(to, from, G_FILE_COPY_NOFOLLOW_SYMLINKS | G_FILE_COPY_NO_FALLBACK_FOR_MOVE,
                         NULL, NULL, NULL, &err))
        {
            char* problem = g_strdup_printf(_("%u of %u items were put back, then: %s"),
                                            i, e->from->len, err->message);

            g_error_free(err);
            return problem;
        }
        if (e->type == UNDO_TRASH && i < e->info->len)
            g_unlink(g_ptr_array_index(e->info, i)); /* it is not in the trash can any more */
    }
    return NULL;
}

void fm_undo_last(GtkWindow* parent)
{
    UndoEntry* e = g_queue_pop_head(&history);
    char* problem;

    if (!e)
    {
        show_info(parent, _("Nothing to undo."));
        return;
    }
    if (e->problem)
        problem = g_strdup(e->problem);
    else
    {
        problem = check_entry(e);
        if (!problem)
            problem = run_entry(e);
    }
    if (problem)
    {
        char* msg = g_strdup_printf(_("Failed operation, edge case happened: %s."), problem);

        fm_show_error(parent, _("Undo failed"), msg);
        g_free(msg);
        g_free(problem);
    }
    entry_free(e); /* done with it, one way or the other */
}
