package com.shivakashyap.prismrender

import android.content.Context
import android.net.Uri
import androidx.documentfile.provider.DocumentFile
import java.io.File
import java.nio.file.Files

object SceneEditorStorage {
    fun saveCopy(context: Context, parentUri: Uri, name: String, source: File): Uri {
        require(name.isNotBlank() && name.length<=80 && name!="." && name!=".." &&
            name.none { it=='/' || it=='\\' || it=='\u0000' || it==':' }) { "Choose a valid new folder name" }
        val parent=DocumentFile.fromTreeUri(context,parentUri) ?: error("Cannot open destination")
        require(parent.isDirectory && parent.canWrite()) { "Destination is not writable" }
        require(parent.findFile(name)==null) { "A folder with this name already exists. Choose a new name." }
        val destination=parent.createDirectory(name) ?: error("Cannot create destination folder")
        try {
            require(destination.name==name) { "Storage provider changed the folder name" }
            fun copy(dir: File, target: DocumentFile) {
                require(!Files.isSymbolicLink(dir.toPath())) { "Project contains a symbolic link" }
                val children=dir.listFiles() ?: error("Cannot read project directory")
                for(file in children) {
                    require(!Files.isSymbolicLink(file.toPath())) { "Project contains a symbolic link" }
                    if(file.name=="scene_edits.json.tmp")continue
                    if(file.isDirectory) {
                        val child=target.createDirectory(file.name) ?: error("Cannot copy ${file.name}")
                        require(child.name==file.name) { "Storage provider changed a directory name" }
                        copy(file,child)
                    } else {
                        val child=target.createFile("application/octet-stream",file.name) ?: error("Cannot copy ${file.name}")
                        require(child.name==file.name) { "Storage provider changed a filename" }
                        context.contentResolver.openOutputStream(child.uri,"w")?.use { out ->
                            if(file.parentFile.canonicalFile==source.canonicalFile &&
                                (file.name=="project.json" || file.name=="manifest.json")) {
                                val text=SceneEditorSession.namedManifest(file.readText(),file.name=="project.json",name)
                                out.write(text.toByteArray(Charsets.UTF_8))
                            } else file.inputStream().use { it.copyTo(out,64*1024) }
                        } ?: error("Cannot write ${file.name}")
                    }
                }
            }
            copy(source,destination)
            return destination.uri
        } catch(error: Exception) {
            destination.delete()
            throw error
        }
    }
}
