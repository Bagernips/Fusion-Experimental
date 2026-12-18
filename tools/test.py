from pathlib import Path
import subprocess as sp,tempfile
root=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix='FusionTests') as folder:
    for name in ['TemporalHistory','StreamSlice','BufferCopyExtent','QueryDependencies','FusionStageKeys','UploadRoute']:
        args=['clang-cl','/nologo','/std:c++20','/EHsc','/I'+str(root/'src'),str(root/'tests/fusion'/(name+'.cpp'))]
        static=name=='BufferCopyExtent'
        sp.run(args+(['/c'] if static else ['/Fe:test.exe']),cwd=folder,check=True)
        if not static:
            sp.run([Path(folder)/'test.exe'],cwd=folder,check=True,timeout=60)
        print('PASS',name)
