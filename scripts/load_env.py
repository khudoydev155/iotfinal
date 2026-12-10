Import("env")

from pathlib import Path


def read_env_file(path: Path) -> dict[str, str]:
    values = {}
    for raw_line in path.read_text(encoding="utf-8").splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, value = line.split("=", 1)
        value = value.strip()
        if len(value) >= 2 and value[0] == value[-1] and value[0] in ("'", '"'):
            quote = value[0]
            value = value[1:-1]
            value = value.replace(f"\\{quote}", quote).replace("\\\\", "\\")
        values[key.strip()] = value
    return values


def cpp_string(value: str) -> str:
    escaped = (
        value.replace("\\", "\\\\")
        .replace('"', '\\"')
        .replace("\n", "\\n")
        .replace("\r", "\\r")
    )
    return f'"{escaped}"'


project_dir = Path(env.subst("$PROJECT_DIR"))
env_file = project_dir / ".env"
example_file = project_dir / ".env.example"

if env_file.is_file():
    source_file = env_file
elif example_file.is_file():
    source_file = example_file
    print("[env] WARN: .env not found, falling back to .env.example (copy .env.example to .env and add your Blynk credentials).")
else:
    raise RuntimeError("Neither .env nor .env.example found in project root.")

values = read_env_file(source_file)
required = (
    "WIFI_SSID",
    "WIFI_PASSWORD",
    "BLYNK_TEMPLATE_ID",
    "BLYNK_TEMPLATE_NAME",
    "BLYNK_AUTH_TOKEN",
)
missing = [key for key in required if key not in values]
if missing:
    raise RuntimeError(f"Missing required settings in {source_file.name}: {', '.join(missing)}")

header = "\n".join(
    (
        "#pragma once",
        f"#define WIFI_SSID {cpp_string(values['WIFI_SSID'])}",
        f"#define WIFI_PASSWORD {cpp_string(values['WIFI_PASSWORD'])}",
        f"#define BLYNK_TEMPLATE_ID {cpp_string(values['BLYNK_TEMPLATE_ID'])}",
        f"#define BLYNK_TEMPLATE_NAME {cpp_string(values['BLYNK_TEMPLATE_NAME'])}",
        f"#define BLYNK_AUTH_TOKEN {cpp_string(values['BLYNK_AUTH_TOKEN'])}",
        "",
    )
)

build_dir = Path(env.subst("$BUILD_DIR"))
build_dir.mkdir(parents=True, exist_ok=True)
(build_dir / "secrets.h").write_text(header, encoding="utf-8")
env.Append(CPPPATH=[str(build_dir)])
