package com.silicium.sicommand

import android.content.Intent
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.lifecycle.ViewModelProvider
import com.silicium.sicommand.ui.ConfirmDialogState
import com.silicium.sicommand.ui.SiCommanderApp
import com.silicium.sicommand.ui.SiCommanderViewModel
import com.silicium.sicommand.ui.theme.SiCommanderTheme

class MainActivity : ComponentActivity() {

    companion object {
        const val EXTRA_PROMPT_BOOT_WINDOWS = "com.silicium.sicommand.EXTRA_PROMPT_BOOT_WINDOWS"
    }

    private lateinit var viewModel: SiCommanderViewModel

    private val pickLocalUefiLauncher = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri != null) viewModel.stageLocalUefiImage(uri)
    }

    private val pickWindowsFileLauncher = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri != null) viewModel.copyFileToWindowsInbox(uri)
    }

    private val pickBootEfiLauncher = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri != null) viewModel.stageLocalBootEfi(uri)
    }

    private val pickFileForManagerLauncher = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri != null) viewModel.importUriToCurrentDir(uri)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()

        viewModel = ViewModelProvider(
            this,
            ViewModelProvider.AndroidViewModelFactory.getInstance(application)
        )[SiCommanderViewModel::class.java]

        handleTileIntent(intent)

        setContent {
            SiCommanderTheme {
                SiCommanderApp(
                    viewModel = viewModel,
                    onPickLocalUefi = { pickLocalUefiLauncher.launch(arrayOf("*/*")) },
                    onPickWindowsFile = { pickWindowsFileLauncher.launch(arrayOf("*/*")) },
                    onPickBootEfi = { pickBootEfiLauncher.launch(arrayOf("*/*")) },
                    onImportFileToCurrentDir = { pickFileForManagerLauncher.launch(arrayOf("*/*")) }
                )
            }
        }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        handleTileIntent(intent)
    }

    private fun handleTileIntent(intent: Intent?) {
        if (intent?.getBooleanExtra(EXTRA_PROMPT_BOOT_WINDOWS, false) == true) {
            intent.removeExtra(EXTRA_PROMPT_BOOT_WINDOWS)
            viewModel.showDialog(ConfirmDialogState.BootWindows)
        }
    }
}
