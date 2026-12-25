// SPDX-License-Identifier: GPL-3.0-or-later
//! Standalone CLI worker binary for out-of-process VTracer execution.

use omega_vtracer::{default_config_for_preset, trace_rgba};
use std::env;

fn main() {
    let args: Vec<String> = env::args().collect();
    if args.iter().any(|a| a == "--version") {
        println!("omega-vtracer-worker 0.1.0");
        return;
    }
    if args.iter().any(|a| a == "--self-test") {
        let mut rgba = vec![0u8; 8 * 8 * 4];
        for y in 1..7 {
            for x in 1..7 {
                let i = (y * 8 + x) * 4;
                rgba[i] = 25;
                rgba[i + 1] = 120;
                rgba[i + 2] = 220;
                rgba[i + 3] = 255;
            }
        }
        let cfg = default_config_for_preset(0);
        match trace_rgba(&rgba, 8, 8, &cfg) {
            Ok(out) => {
                println!(
                    "{{\"status\":\"completed\",\"path_count\":{},\"node_count\":{}}}",
                    out.path_count, out.node_count
                );
                return;
            }
            Err(e) => {
                eprintln!("{{\"status\":\"failed\",\"error\":\"{}\"}}", e);
                std::process::exit(1);
            }
        }
    }
    println!("{{\"protocol\":1,\"worker\":\"vtracer\",\"modes\":[\"color\",\"binary\"]}}");
}
