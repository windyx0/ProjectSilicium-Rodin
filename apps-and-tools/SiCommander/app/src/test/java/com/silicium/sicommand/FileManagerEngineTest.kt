package com.silicium.sicommand

import com.silicium.sicommand.core.FileManagerEngine
import com.silicium.sicommand.core.FileSortMode
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class FileManagerEngineTest {

    @Test
    fun parseStatListingHandlesSpacesParensCyrillicPipesAndSymlinks() {
        val raw = """
            directory|4096|1796275665|drwxr-xr-x|./Program Files (x86)
            regular file|2048|1796275700|-rw-r--r--|./Отчёт | финальный.txt
            symbolic link|21|1796275800|lrwxrwxrwx|./latest_link
            regular empty file|0|1796275900|-rw-r--r--|./.hidden_flag
            malformed line without pipes
            
        """.trimIndent()

        val entries = FileManagerEngine.parseStatListing("/mnt/sicommander/windows/", raw)
        assertEquals(4, entries.size)

        val pf = entries[0]
        assertEquals("Program Files (x86)", pf.name)
        assertEquals("/mnt/sicommander/windows/Program Files (x86)", pf.path)
        assertTrue(pf.isDirectory)
        assertFalse(pf.isSymlink)
        assertEquals(0L, pf.sizeBytes)

        val pipeFile = entries[1]
        assertEquals("Отчёт | финальный.txt", pipeFile.name)
        assertEquals("/mnt/sicommander/windows/Отчёт | финальный.txt", pipeFile.path)
        assertFalse(pipeFile.isDirectory)
        assertEquals(2048L, pipeFile.sizeBytes)

        val sym = entries[2]
        assertEquals("latest_link", sym.name)
        assertTrue(sym.isSymlink)
        assertFalse(sym.isDirectory)

        val hiddenFiltered = FileManagerEngine.sortAndFilter(entries, showHidden = false, FileSortMode.NAME_ASC, "")
        assertEquals(3, hiddenFiltered.size)
        assertEquals("Program Files (x86)", hiddenFiltered[0].name)

        val searchFiltered = FileManagerEngine.sortAndFilter(entries, showHidden = true, FileSortMode.NAME_ASC, "финальн")
        assertEquals(1, searchFiltered.size)
        assertEquals("Отчёт | финальный.txt", searchFiltered[0].name)
    }

    @Test
    fun sortModesKeepDirectoriesFirst() {
        val raw = """
            regular file|500|100|-rw-r--r--|./z_file.txt
            regular file|5000|300|-rw-r--r--|./a_file.txt
            directory|4096|50|drwxr-xr-x|./m_dir
        """.trimIndent()
        val entries = FileManagerEngine.parseStatListing("/sdcard", raw)

        val bySize = FileManagerEngine.sortAndFilter(entries, true, FileSortMode.SIZE_DESC, "")
        assertEquals("m_dir", bySize[0].name)
        assertEquals("a_file.txt", bySize[1].name)
        assertEquals("z_file.txt", bySize[2].name)

        val byDate = FileManagerEngine.sortAndFilter(entries, true, FileSortMode.DATE_DESC, "")
        assertEquals("m_dir", byDate[0].name)
        assertEquals("a_file.txt", byDate[1].name)
        assertEquals("z_file.txt", byDate[2].name)

        val byNameDesc = FileManagerEngine.sortAndFilter(entries, true, FileSortMode.NAME_DESC, "")
        assertEquals("m_dir", byNameDesc[0].name)
        assertEquals("z_file.txt", byNameDesc[1].name)
        assertEquals("a_file.txt", byNameDesc[2].name)
    }

    @Test
    fun dangerousDeletePathsAreBlocked() {
        val blocked = listOf(
            "/",
            "/system",
            "/system/",
            "/vendor",
            "/data",
            "/sdcard",
            "/storage/self/primary",
            "/storage/emulated/0",
            "/mnt/sicommander/windows",
            "/mnt/sicommander/esp",
            "/dev/block/sdc92",
            "/dev/block/by-name/boot_a"
        )
        blocked.forEach { p ->
            assertTrue("Should block $p", FileManagerEngine.isDangerousDeletePath(p))
        }

        val allowed = listOf(
            "/mnt/sicommander/windows/SiCommander_Inbox/test.txt",
            "/mnt/sicommander/esp/EFI/Boot/BOOTAA64.EFI.bak",
            "/sdcard/Download/archive.zip"
        )
        allowed.forEach { p ->
            assertFalse("Should allow $p", FileManagerEngine.isDangerousDeletePath(p))
        }
    }

    @Test
    fun pathHelpersAndFormattingWork() {
        assertEquals("/a/b/c", FileManagerEngine.normalizePath("//a///b/c/"))
        assertEquals("/", FileManagerEngine.normalizePath("///"))
        assertEquals("/a/b", FileManagerEngine.parentPathOf("/a/b/c"))
        assertEquals("/", FileManagerEngine.parentPathOf("/a"))
        assertEquals("/", FileManagerEngine.parentPathOf("/"))
        assertEquals("/a/b/file.txt", FileManagerEngine.joinPath("/a/b/", "file.txt"))
        assertEquals("/file.txt", FileManagerEngine.joinPath("/", "file.txt"))

        assertEquals("512 B", FileManagerEngine.formatFileSize(512))
        assertEquals("2.0 KB", FileManagerEngine.formatFileSize(2048))
        assertEquals("1.5 MB", FileManagerEngine.formatFileSize(1536 * 1024))

        assertTrue(FileManagerEngine.isLikelyTextFile("dxvk.conf"))
        assertTrue(FileManagerEngine.isLikelyTextFile("startup.nsh"))
        assertTrue(FileManagerEngine.isLikelyTextFile("mt6899gpu.log"))
        assertFalse(FileManagerEngine.isLikelyTextFile("vulkan_panfrost.dll"))
        assertFalse(FileManagerEngine.isLikelyTextFile("Mu-rodin.img"))

        assertTrue(FileManagerEngine.isValidEntryName("new folder (1)"))
        assertFalse(FileManagerEngine.isValidEntryName(".."))
        assertFalse(FileManagerEngine.isValidEntryName("a/b"))
        assertFalse(FileManagerEngine.isValidEntryName("   "))
    }
}
