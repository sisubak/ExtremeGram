import json
import sys
import tempfile
from pathlib import Path

source = (Path(__file__).resolve().parents[1] / "SourceFiles/plugins/plugin_pyshims.cpp").read_text()
parser = source.split('const char kExteraUtilsMetadataParserModule[] = R"PY(')[1].split(')PY"')[0]
scope = {}
exec(parser, scope)
read = scope["get_metadata"]
with tempfile.TemporaryDirectory() as directory:
    path = Path(directory) / "example.plugin"
    path.write_text('from android.animation import Animator\nraise RuntimeError("no execution")\n')
    assert read(path)["android"] == "android.animation"
    path.write_text('from android_utils import run_on_ui_thread\n__id__ = "demo"\n')
    assert read(path) == {"id": "demo"}
    path.write_text('from android.animation import Animator\n__id__ = "type_flow_exteraflow"\n')
    assert "flow" not in read(path)
    path.write_text(path.read_text() + """
class TypeFlowPlugin(BasePlugin): pass
class SmoothTextWatcher: pass
SPEED_DURATIONS_MS = (45, 65, 85, 110, 150, 200, 270)
TYPE_STYLE_LABELS_RU = ["a","b","c","d","e","f","g","h","i","j","k","l"]
raise RuntimeError("no execution")
""")
    assert len(json.loads(read(path)["flow"])["styles"]) == 12
if len(sys.argv) > 1:
    metadata = read(sys.argv[1])
    assert metadata["id"] == "type_flow_exteraflow"
    profile = json.loads(metadata["flow"])
    assert len(profile["styles"]) == 12
    assert profile["durations"] == [45, 65, 85, 110, 150, 200, 270]
