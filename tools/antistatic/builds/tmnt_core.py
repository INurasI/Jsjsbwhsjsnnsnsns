"""TMNT (2007) PC, the executables that are not packed: TMNT.exe with base.dll (static import) and local.dll (loaded
at run time). Addresses and hashes only; no code or data from the game. TMNTGame.exe is packed and protect.* is a
protection layer: both are out of scope and are never listed here."""
NAME = 'tmnt-2007-core'
MODULES = [
    # explicit bases keep the three images apart (the translator refuses overlapping preferred bases);
    # a base other than the preferred one applies the module's relocations
    dict(file='TMNT.exe', sha256='a0839f451c95d060981efdc75d210e2f95a372bd121e2155338b7cc082587a99', base=0x00400000),
    dict(file='base.dll', sha256='74359a0ce66a7456830ef1bf0507a8e3ebf9e48e3f7ea2755db01491c06010ee', base=0x10000000),
    dict(file='local.dll', sha256='4263704a8ab97cb47b621492c2bc9a8f41bb8f99f23615393fdd76d18eb2c4e3', base=0x20000000,
         load='runtime'),
    # the Microsoft runtime DLLs of the archive (translated from the originals, as the reference project does)
    dict(file='msvcr71.dll', sha256='8094af5ee310714caebccaeee7769ffb08048503ba478b879edfef5f1a24fefe', base=0x32000000),
    dict(file='msvcp71.dll', sha256='df96156f6a548fd6fe5672918de5ae4509d3c810a57bffd2a91de45a3ed5b23b', base=0x31000000),
    dict(file='MFC71.dll', sha256='4da5efdc46d126b45daeee8bc69c0ba2aa243589046b7dfd12a7e21b9bee6a32', base=0x30000000),
]
EXTRA_ENTRIES = []
NOT_ENTRIES = []
JUMP_TABLES = {}
# imports that never return (the C runtime's throw and terminate, and process exit)
NORETURN_IMPORTS = ['ExitProcess', 'ExitThread', 'TerminateProcess', '_exit', 'exit', 'abort',
                    '_CxxThrowException', '?terminate@@YAXXZ']
