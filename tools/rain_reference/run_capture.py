from pathlib import Path
import traceback
import unreal

try:
    script = Path(__file__).with_name('capture_reference.py')
    exec(compile(script.read_text(encoding='utf-8'), str(script), 'exec'), globals())
except Exception:
    Path(__file__).with_name('capture-error.txt').write_text(traceback.format_exc(), encoding='utf-8')
    unreal.log_error(traceback.format_exc())
    unreal.SystemLibrary.quit_editor()
