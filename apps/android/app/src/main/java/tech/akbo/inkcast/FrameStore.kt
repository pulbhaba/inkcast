package tech.akbo.inkcast

import android.content.ContentResolver
import android.content.ContentValues
import android.net.Uri
import android.os.Environment
import android.provider.MediaStore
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
        saved += uri
    }
}
