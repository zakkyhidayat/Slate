package com.slate

import android.content.ContentProvider
import android.content.ContentValues
import android.database.Cursor
import android.database.MatrixCursor
import android.net.Uri

/**
 * Read-only: lets the PC ask one question before this app is running, namely
 * whether to open it when the tablet is plugged in. It answers a single value
 * and accepts no writes, so exporting it exposes nothing else.
 *
 * `adb shell content query --uri content://com.slate.settings/open_when_plugged_in`
 * prints `value=1` or `value=0`.
 */
class SettingsProvider : ContentProvider() {
    override fun onCreate(): Boolean = true

    override fun query(
        uri: Uri,
        projection: Array<String>?,
        selection: String?,
        selectionArgs: Array<String>?,
        sortOrder: String?,
    ): Cursor? {
        if (uri.path != "/open_when_plugged_in") return null
        val value = Prefs(context ?: return null).openWhenPluggedIn
        return MatrixCursor(arrayOf("value")).apply { addRow(arrayOf(if (value) 1 else 0)) }
    }

    override fun getType(uri: Uri): String? = null
    override fun insert(uri: Uri, values: ContentValues?): Uri? = null
    override fun delete(uri: Uri, selection: String?, selectionArgs: Array<String>?): Int = 0
    override fun update(uri: Uri, values: ContentValues?, selection: String?, selectionArgs: Array<String>?): Int = 0
}
