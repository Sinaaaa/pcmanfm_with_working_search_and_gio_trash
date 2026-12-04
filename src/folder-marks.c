/*
 *      folder-marks.c: colored marks for folders (View > Marking of the selected file)
 *
 *      A marked folder gets the color of its mark on its text label in the
 *      file view (see name_trunc_data_func() in tab-page.c). The marks are
 *      kept per configuration profile in <profile dir>/marks.conf,
 *      one line per mark:
 *
 *          #RRGGBB TAB <URI of the folder>
 *
 *      The color itself is saved, not its position in the palette, so the
 *      palette below can be edited, reordered or extended at any time without
 *      changing the folders that are already marked.
 *
 *      This program is free software; you can redistribute it and/or modify
 *      it under the terms of the GNU General Public License as published by
 *      the Free Software Foundation; either version 2 of the License, or
 *      (at your option) any later version.
 *
 *      This program is distributed in the hope that it will be useful,
 *      but WITHOUT ANY WARRANTY; without even the implied warranty of
 *      MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *      GNU General Public License for more details.
 *
 *      You should have received a copy of the GNU General Public License
 *      along with this program; if not, write to the Free Software
 *      Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston,
 *      MA 02110-1301, USA.
 */

#ifdef HAVE_CONFIG_H
# include <config.h>
#endif

#include "folder-marks.h"

#include <glib/gstdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <string.h>

#include "pcmanfm.h" /* pcmanfm_get_profile_dir() */

/* ======================= THE PALETTE: edit this list =======================
 * RRGGBB hex codes (a leading # is fine too). One menu strip per entry, in this
 * order; add or remove lines freely. The color is used as the label's text
 * color as it is, on light and dark themes alike. */
static const char* const mark_palette[] =
{
    "9b6414",
    "c790ed",
    "DF0824",
    "2db59f",
    "2C74D8",
    "5C82B7",
    "e3c22f",
    "77E0DD",
    "E0C677",
    "FF4C00",
    "A5FF00",
    "90EE90",
};
/* ======================================================================== */

/* FmPath* (own reference) -> GUINT_TO_POINTER(color) */
static GHashTable* marks = NULL;

/* "RRGGBB" or "#RRGGBB" -> 0x01RRGGBB, 0 if it is not a color */
static guint parse_color(const char* hex)
{
    char* end;
    gulong v;

    if (!hex)
        return 0;
    if (*hex == '#')
        hex++;
    if (strlen(hex) != 6 || !g_ascii_isxdigit(hex[0]))
        return 0;
    v = strtoul(hex, &end, 16);
    if (*end != '\0')
        return 0;
    return 0x01000000u | (guint)v;
}

int fm_folder_marks_n_colors(void)
{
    return (int)G_N_ELEMENTS(mark_palette);
}

guint fm_folder_marks_color(int idx)
{
    if (idx < 0 || idx >= fm_folder_marks_n_colors())
        return 0;
    return parse_color(mark_palette[idx]);
}

static char* marks_file_name(gboolean create_dir)
{
    char* dir = pcmanfm_get_profile_dir(create_dir);
    char* file = g_build_filename(dir, "marks.conf", NULL);

    g_free(dir);
    return file;
}

static void marks_load(void)
{
    char *file, *contents = NULL;

    if (marks)
        return;
    marks = g_hash_table_new_full((GHashFunc)fm_path_hash, (GEqualFunc)fm_path_equal,
                                  (GDestroyNotify)fm_path_unref, NULL);
    file = marks_file_name(FALSE);
    if (g_file_get_contents(file, &contents, NULL, NULL))
    {
        char** lines = g_strsplit(contents, "\n", -1);
        char** line;

        for (line = lines; *line; line++)
        {
            char* tab = strchr(*line, '\t');
            guint color;
            FmPath* path;

            if (!tab) /* empty line, comment or garbage */
                continue;
            *tab = '\0';
            g_strstrip(*line);
            color = (**line == '#') ? parse_color(*line) : 0; /* colors by name are from an older version */
            if (!color)
                continue;
            path = fm_path_new_for_uri(g_strstrip(tab + 1));
            if (path) /* the table owns the reference now */
                g_hash_table_replace(marks, path, GUINT_TO_POINTER(color));
        }
        g_strfreev(lines);
        g_free(contents);
    }
    g_free(file);
}

static void marks_save(void)
{
    GString* out = g_string_new("# PCManFM folder marks: #RRGGBB TAB <folder URI>\n");
    GHashTableIter it;
    gpointer key, value;
    char* dir;
    char* file;

    g_hash_table_iter_init(&it, marks);
    while (g_hash_table_iter_next(&it, &key, &value))
    {
        guint color = GPOINTER_TO_UINT(value);
        char* uri = fm_path_to_uri((FmPath*)key); /* percent-escaped: no TAB or newline in it */

        g_string_append_printf(out, "#%06X\t%s\n", color & 0xffffff, uri);
        g_free(uri);
    }
    dir = pcmanfm_get_profile_dir(TRUE); /* creates the profile dir if needed */
    g_free(dir);
    file = marks_file_name(FALSE);
    if (!g_file_set_contents(file, out->str, out->len, NULL))
        g_warning("folder marks: could not save %s", file);
    g_free(file);
    g_string_free(out, TRUE);
}

gboolean fm_folder_marks_is_empty(void)
{
    marks_load();
    return g_hash_table_size(marks) == 0;
}

guint fm_folder_marks_get(FmPath* path)
{
    marks_load();
    if (!path || g_hash_table_size(marks) == 0)
        return 0;
    return GPOINTER_TO_UINT(g_hash_table_lookup(marks, path));
}

/* returns whether anything changed */
static gboolean marks_apply(FmPath* path, guint color)
{
    if (!path)
        return FALSE;
    if (color)
    {
        if (GPOINTER_TO_UINT(g_hash_table_lookup(marks, path)) == (color | 0x01000000u))
            return FALSE;
        g_hash_table_replace(marks, fm_path_ref(path), GUINT_TO_POINTER(color | 0x01000000u));
        return TRUE;
    }
    return g_hash_table_remove(marks, path);
}

static void marks_changed(void)
{
    marks_save();
    /* every tab page listens to this and redraws its labels */
    fm_config_emit_changed(fm_config, "folder_marks");
}

void fm_folder_marks_set(FmPath* path, guint color)
{
    marks_load();
    if (marks_apply(path, color))
        marks_changed();
}

void fm_folder_marks_set_files(FmFileInfoList* files, guint color)
{
    gboolean changed = FALSE;
    GList* l;

    marks_load();
    if (!files)
        return;
    for (l = fm_file_info_list_peek_head_link(files); l; l = l->next)
    {
        FmFileInfo* fi = FM_FILE_INFO(l->data);

        if (marks_apply(fm_file_info_get_path(fi), color))
            changed = TRUE;
    }
    if (changed)
        marks_changed();
}

/* Path of marks.conf (new reference). The file is written first if there is
 * none yet, so that there is always something to show. */
FmPath* fm_folder_marks_get_file_path(void)
{
    char* file = marks_file_name(TRUE); /* creates the profile dir if needed */
    FmPath* path;

    marks_load();
    if (!g_file_test(file, G_FILE_TEST_EXISTS))
        marks_save();
    path = fm_path_new_for_path(file);
    g_free(file);
    return path;
}

/* Go through all marks and remove those whose file or folder is gone. Local
 * paths are checked directly (a broken symlink still counts as existing),
 * everything else (sftp://, smb://, trash:///, ...) through GIO without
 * mounting anything: what is not connected right now counts as gone, just like
 * a mark on an unplugged drive. A server that is mounted but not answering can
 * make this wait for its timeout. Returns the number of removed marks;
 * @n_checked, if given, gets the number of marks that were looked at. */
int fm_folder_marks_scrub(int* n_checked)
{
    GHashTableIter it;
    gpointer key;
    int checked = 0, removed = 0;

    marks_load();
    g_hash_table_iter_init(&it, marks);
    while (g_hash_table_iter_next(&it, &key, NULL))
    {
        FmPath* path = (FmPath*)key;
        gboolean exists;

        checked++;
        if (fm_path_is_native(path))
        {
            char* str = fm_path_to_str(path);
            GStatBuf st;

            exists = (g_lstat(str, &st) == 0);
            g_free(str);
        }
        else
        {
            GFile* gf = fm_path_to_gfile(path);
            GFileInfo* info = g_file_query_info(gf, G_FILE_ATTRIBUTE_STANDARD_TYPE,
                                                G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL, NULL);

            exists = (info != NULL);
            if (info)
                g_object_unref(info);
            g_object_unref(gf);
        }
        if (!exists)
        {
            g_hash_table_iter_remove(&it);
            removed++;
        }
    }
    if (removed)
        marks_changed();
    if (n_checked)
        *n_checked = checked;
    return removed;
}
