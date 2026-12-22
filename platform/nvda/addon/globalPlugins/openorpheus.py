# OpenOrpheus for NVDA: its configuration program, OpenOConfig.exe, in NVDA's
# Tools menu, to make voices and change them.
#
# The program is the 32-bit build, which every Windows runs whichever NVDA is, beside
# the driver's 32-bit OpenOrpheus.dll and the voices, and it
# keeps its voices and settings where the engine reads them: the voice lists in
# the user's settings folder and the settings in HKEY_CURRENT_USER. The engine
# reads both when it starts, so when the program is closed and OpenOrpheus is
# NVDA's synthesizer, the synthesizer is loaded again: what was made or changed
# is there at once. The program is started on its own and not through the
# engine's TTSDialog, which holds the engine until the program closes, and so
# would keep NVDA from speaking while it is open. A program already open is
# brought forward, as the program itself does when it is started again.

import ctypes
import os
import subprocess
import threading

import globalPluginHandler
import globalVars
import gui
import synthDriverHandler
import wx
from logHandler import log

DRIVER = "openorpheus"
FOLDER = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "synthDrivers", DRIVER)
PROGRAM = os.path.join(FOLDER, "OpenOConfig.exe")
# The program's window: its class and title (platform/windows/openoconfig)
WINDOW = "OpenOConfig"
# The page it opens on: the voices
PAGE = "-voices"


def _reloadSynth():
	"""Load OpenOrpheus again if it is NVDA's synthesizer, so that its engine reads
	the voices and settings the program saved."""
	synth = synthDriverHandler.getSynth()
	if synth is not None and synth.name == DRIVER:
		synthDriverHandler.setSynth(DRIVER)


class GlobalPlugin(globalPluginHandler.GlobalPlugin):
	def __init__(self):
		super().__init__()
		self._item = None
		self._process = None
		# no programs started from NVDA's secure screens
		if globalVars.appArgs.secure or not os.path.isfile(PROGRAM):
			return
		tray = gui.mainFrame.sysTrayIcon
		self._item = tray.toolsMenu.Append(
			wx.ID_ANY,
			"Configure &OpenOrpheus...",
			"Make OpenOrpheus voices and change them, and OpenOrpheus's other settings.",
		)
		tray.Bind(wx.EVT_MENU, self._onConfigure, self._item)

	def terminate(self):
		if self._item is not None:
			try:
				gui.mainFrame.sysTrayIcon.toolsMenu.Remove(self._item.Id)
				self._item.Destroy()
			except (RuntimeError, AttributeError):
				pass
			self._item = None
		super().terminate()

	def _onConfigure(self, evt):
		if self._process is not None and self._process.poll() is None:
			window = ctypes.windll.user32.FindWindowW(WINDOW, WINDOW)
			if window:
				ctypes.windll.user32.SetForegroundWindow(window)
			return
		try:
			self._process = subprocess.Popen([PROGRAM, PAGE], cwd=FOLDER)
		except OSError:
			log.error("OpenOrpheus: could not start its configuration program", exc_info=True)
			return
		threading.Thread(target=self._wait, args=(self._process,), name="OpenOConfig", daemon=True).start()

	def _wait(self, process):
		process.wait()
		wx.CallAfter(_reloadSynth)
