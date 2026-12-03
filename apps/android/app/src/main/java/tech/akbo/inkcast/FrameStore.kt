package tech.akbo.inkcast

import android.content.ContentResolver
import android.content.ContentValues
import android.net.Uri
import android.os.Build
import android.os.Environment
import android.provider.MediaStore
import java.io.File
import java.io.IOException
import java.util.concurrent.CopyOnWriteArrayList

/**
 * Saves each page the gate sends as Pictures/Inkcast/<session>/frame-0001.jpg, and so on, where a computer or the
 * share sheet can reach it. They are kept alongside sending, so a session can be run through `inkcast debug` later.
 */
class FrameStore(private val resolver: ContentResolver, val session: String) {
    private val saved = CopyOnWriteArrayList<Uri>()

    val frames: List<Uri> get() = saved.toList()

    fun save(jpeg: ByteArray) {
        val name = "frame-%04d.jpg".format(saved.size + 1)
        saved += if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) saveToMediaStore(name, jpeg) else saveToFile(name, jpeg)
    }

    private fun saveToMediaStore(name: String, jpeg: ByteArray): Uri {
        val values = ContentValues().apply {
            put(MediaStore.Images.Media.DISPLAY_NAME, name)
            put(MediaStore.Images.Media.MIME_TYPE, "image/jpeg")
            put(MediaStore.Images.Media.RELATIVE_PATH, "${Environment.DIRECTORY_PICTURES}/Inkcast/$session")
            put(MediaStore.Images.Media.IS_PENDING, 1)
        }
        val uri = resolver.insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, values)
            ?: throw IOException("cannot create $name")
        val stream = resolver.openOutputStream(uri) ?: throw IOException("cannot write $name")
        stream.use { it.write(jpeg) }
        resolver.update(uri, ContentValues().apply { put(MediaStore.Images.Media.IS_PENDING, 0) }, null, null)
        return uri
    }

    /** Android 9: writes the file itself, with the storage permission, then adds it to MediaStore for sharing. */
    @Suppress("DEPRECATION")
    private fun saveToFile(name: String, jpeg: ByteArray): Uri {
        val folder = File(Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_PICTURES), "Inkcast/$session")
        if (!folder.isDirectory && !folder.mkdirs()) {
            throw IOException("cannot create $folder")
        }
        val file = File(folder, name)
        file.writeBytes(jpeg)
        val values = ContentValues().apply {
            put(MediaStore.Images.Media.DISPLAY_NAME, name)
            put(MediaStore.Images.Media.MIME_TYPE, "image/jpeg")
            put(MediaStore.Images.Media.DATA, file.absolutePath)
        }
        return resolver.insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, values)
            ?: throw IOException("cannot add $name to MediaStore")
    }
}
