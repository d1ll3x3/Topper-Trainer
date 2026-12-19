use std::fs;
use std::path::Path;

fn sources(dir: &Path, out: &mut Vec<std::path::PathBuf>) {
    let mut entries: Vec<_> = fs::read_dir(dir).expect("port/ is missing").flatten().map(|e| e.path()).collect();
    entries.sort();
    for path in entries {
        if path.is_dir() && path.file_name().is_some_and(|n| n != "include") {
            sources(&path, out);
        } else if path.extension().is_some_and(|e| e == "cpp") {
            out.push(path);
        }
    }
}

fn main() {
    println!("cargo::rerun-if-changed=port");
    let mut files = Vec::new();
    sources(Path::new("port"), &mut files);
    cc::Build::new()
        .cpp(true)
        .std("c++20")
        .opt_level(2)
        .include("port")
        .include("port/original")
        .include("port/include")
        // The library exports src/lib.rs's entry, which calls this one.
        .define("pengvin_mod_entry", "topper_trainer_mod_entry")
        .flag("-fvisibility=hidden")
        .flag("-fvisibility-inlines-hidden")
        .flag("-Wno-unused-parameter")
        .flag("-Wno-attributes")
        .files(&files)
        .compile("topper_trainer_cpp");
    for arg in ["-Wl,-z,defs", "-Wl,-z,now"] {
        println!("cargo::rustc-cdylib-link-arg={arg}");
    }
}
