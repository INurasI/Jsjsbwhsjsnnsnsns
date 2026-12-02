"""TMNT (2007) PC: DeviceMapper.exe, on its own. Addresses and hashes only; no code or data from the game."""
NAME = 'tmnt-2007-devicemapper'
MODULES = [
    dict(file='DeviceMapper.exe', sha256='278e6b572289e461ccad33f123901c02b2307516ba328c443e07312ad8b36150'),
]
EXTRA_ENTRIES = []
NOT_ENTRIES = []
JUMP_TABLES = {}
NORETURN_IMPORTS = ['ExitProcess', 'ExitThread', 'TerminateProcess', '_exit', 'exit', 'abort',
                    '_CxxThrowException', '?terminate@@YAXXZ']
