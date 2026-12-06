/**
 *
 *  Copyright (C) 2019-2026 Roman Pauer
 *
 *  Permission is hereby granted, free of charge, to any person obtaining a copy of
 *  this software and associated documentation files (the "Software"), to deal in
 *  the Software without restriction, including without limitation the rights to
 *  use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
 *  of the Software, and to permit persons to whom the Software is furnished to do
 *  so, subject to the following conditions:
 *
 *  The above copyright notice and this permission notice shall be included in all
 *  copies or substantial portions of the Software.
 *
 *  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 *  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 *  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 *  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 *  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 *  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 *  SOFTWARE.
 *
 */

// This file is a mechanical Node.js port of llasm/llasm.d from M-HT/SR
// (https://github.com/M-HT/SR) at SR commit ac690ddf. Function and variable
// names follow the D source. Usage: node llasm.js [OPTIONS] INPUT_FILE
//
// Known differences from the D program:
//  - output lines always end with LF (the D program opens the output in text
//    mode, so a Windows build of it writes CRLF)
//  - files are read and written as bytes (latin1), no UTF-8 decoding
//  - macro parameters are ordered by name length with a stable sort (the D
//    sort is unstable; this only matters if a macro argument contains a
//    backslash followed by the name of another parameter of the same length)
//  - uncaught D exceptions (integer conversion overflow in db/dskip values,
//    empty function parameter) print one line and exit with code 1
//  - addition, not in the original: --keep-going replaces the body of a
//    procedure that cannot be converted with a trap and continues (exit code
//    0); without the flag the behaviour is that of the original
'use strict';

const fs = require('fs');
const path = require('path');

// enum ParameterType { Integer, Pointer, Cpu }
const PT_Integer = 0, PT_Pointer = 1, PT_Cpu = 2;
// enum RegisterState { Empty, Read, Write }
const RS_Empty = 0, RS_Read = 1, RS_Write = 2;

function param_struct(type, value, ivalue) {
    return { type: type, value: value, ivalue: (ivalue === undefined) ? 0 : ivalue };
}

let input_filename, output_filename, input_directory, return_procedure, dispatcher_procedure;
let include_directories = [];
let output_preprocessed_file, input_reading_proc, input_reading_dataseg, position_independent_code, old_bitcode, no_tail_calls, pointer_size_64, pointers_with_offset, inline_idiv_instr, inline_float_instr, inline_float2_instr;
let global_optimization_level = 0, procedure_optimization_level = 0;
let function_names = new Map();

let file_input_level = 0;
let file_input_stack = [];
let end_of_input = false;
let current_line = { orig: '', word: '', params: '', param1: '' };

let current_proc = '', current_dataseg = '';
let current_proc_lines = 0, current_dataseg_offset = 0, current_dataseg_numlabels = 0, current_dataseg_numdata = 0;
let current_dataseg_isuninitialized = false;
let proc_instructions = [];
let dataseg_labels = [];
let dataseg_data = [];
let temporary_register_index = 0, label_index = 0;

const macro_list = new Map();
const define_list = new Map();
const extern_list = new Map();
const dataseg_list = new Map();
const dlabel_list = new Map();
const func_list = new Map();
const proc_list = new Map();
let local_proc_names = [];

let used_ctlz_intrinsics, used_bswap_intrinsics, used_sqrt_intrinsics, used_sin_intrinsics, used_cos_intrinsics, used_tan_intrinsics, used_log_intrinsics, used_log10_intrinsics, used_fabs_intrinsics, used_round_intrinsics, used_pow_intrinsics, used_log2_intrinsics, create_ctor_function;

// output: lines are collected in output_lines and periodically packed into
// byte buffers (output_chunks) to keep the JS heap small
let num_output_lines = 0;
let output_lines = [];
const output_chunks = [];

// not in the original
let keep_going = false;
let keep_going_failures = 0;

const num_regs = 12;
const num_regs_valid = 9;
const num_float_regs = 8;
const num_regs64 = 1;
const regs64_start_num = 13;
const registers_base_list = ["eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi", "eflags", "st_top", "st_sw_cond", "st_cw", "tmpadr", "tmpcnd", "tmp0", "tmp1", "tmp2", "tmp3", "tmp4", "tmp5", "tmp6", "tmp7", "tmp8", "tmp9", "tmp10", "tmp11", "tmp12", "tmp13", "tmp14", "tmp15", "tmp16", "tmp17", "tmp18", "tmp19"];
const registers64_base_list = ["ptrofs"];
const keywords_base_list = ["proc", "extern", "define", "macro", "func", "funcp", "funcv", "include", "endp", "endm", "datasegment", "dlabel", "dalign", "db", "dinclude", "daddr", "dskip", "endd"];
const instructions_base_list = [
    "mov reg, reg/const/procaddr/externaddr",
    "add reg, reg, reg/const",
    "sub reg, reg/const, reg/const",
    "shl reg, reg, reg/const",
    "lshr reg, reg, reg/const",
    "ashr reg, reg, reg/const",
    "and reg, reg, reg/const",
    "or reg, reg, reg/const",
    "xor reg, reg, reg/const",
    "load reg, reg/externaddr, const",
    "load8s reg, reg/externaddr, const",
    "load8z reg, reg/externaddr, const",
    "load16s reg, reg/externaddr, const",
    "load16z reg, reg/externaddr, const",
    "store reg/const/procaddr/externaddr, reg/externaddr, const",
    "store8 reg/const, reg/externaddr, const",
    "store16 reg/const, reg/externaddr, const",
    "ext8s reg, reg",
    "ext16s reg, reg",
    "ins16 reg, reg, reg",
    "ins8ll reg, reg, reg",
    "ins8lh reg, reg, reg",
    "ins8hl reg, reg, reg",
    "ins8hh reg, reg, reg",
    "tcall reg/procaddr",
    "ctcallz reg, procaddr",
    "ctcallnz reg, procaddr",
    "cmovz reg, reg, reg/const, reg/const",
    "cmoveq reg, reg/const, reg, reg/const, reg/const",
    "cmovult reg, reg/const, reg, reg/const, reg/const",
    "cmovugt reg, reg/const, reg, reg/const, reg/const",
    "cmovslt reg, reg/const, reg, reg/const, reg/const",
    "cmovsgt reg, reg/const, reg, reg/const, reg/const",
    "call funcaddr [$/reg/const]",
    "mul reg, reg, reg/const",
    "imul reg, reg, reg, reg/const",
    "umul reg, reg, reg, reg/const",
    "ifz reg",
    "ifnz reg",
    "endif",
    "ctlz reg, reg",
    "bswap reg, reg"
];
const instructions_idiv_list = [
    "DIV_64_ZE reg/const",
    "IDIV_64_SE reg/const"
];
const instructions_float_list = [
    "FLDCW_UINT16 reg/const",
    "FNSTCW_VOID",
    "FNSTSW_VOID",
    "FCHS_VOID",
    "FXCH_ST const",
    "FILD_INT32 reg/const",
    "FLD_FLOAT reg/const",
    "FLD_ST const",
    "FLD1_VOID",
    "FLDLG2_VOID",
    "FLDLN2_VOID",
    "FLDZ_VOID",
    "FST_FLOAT",
    "FST_ST const",
    "FSTP_FLOAT",
    "FSTP_ST const",
    "FIADD_INT32 reg/const",
    "FADD_FLOAT reg/const",
    "FADD_ST const",
    "FADD_TO_ST const",
    "FADDP_ST const",
    "FISUB_INT32 reg/const",
    "FISUBR_INT32 reg/const",
    "FSUB_FLOAT reg/const",
    "FSUB_ST const",
    "FSUB_TO_ST const",
    "FSUBP_ST const",
    "FSUBR_FLOAT reg/const",
    "FSUBR_ST const",
    "FSUBRP_ST const",
    "FIMUL_INT32 reg/const",
    "FMUL_FLOAT reg/const",
    "FMUL_ST const",
    "FMUL_TO_ST const",
    "FMULP_ST const",
    "FDIV_FLOAT reg/const",
    "FDIV_ST const",
    "FDIV_TO_ST const",
    "FDIVP_ST const",
    "FDIVR_FLOAT reg/const",
    "FDIVR_ST const",
    "FDIVRP_ST const",
    "FIDIV_INT32 reg/const",
    "FIDIVR_INT32 reg/const",
    "FCOM_FLOAT reg/const",
    "FCOM_ST const",
    "FCOMP_FLOAT reg/const",
    "FCOMP_ST const",
    "FCOMPP_VOID",
    "FUCOM_ST const",
    "FUCOMP_ST const",
    "FUCOMPP_VOID",
    "FSQRT_VOID",
    "FABS_VOID"
];
const instructions_float2_list = [
    "FMOD_VOID",
    "FMODR_VOID",
    "FSIN_VOID",
    "FCOS_VOID",
    "FTAN_VOID",
    "FLOG_VOID",
    "FLOG10_VOID",
    "FROUND_VOID",
    "FPOW_VOID",
    "FPOWR_VOID",
    "FYL2X_VOID"
];

const keywords_list = new Map(), registers_list = new Map(), temp_regs_list = new Map();
const register_numbers_str = new Map();
const register64_numbers_str = new Map();
const instructions_list = new Map();
let register_state = new Array(num_regs).fill(RS_Empty);
let float_reg_state = new Array(num_float_regs).fill(RS_Empty);
let register64_state = new Array(num_regs64).fill(RS_Empty);
let current_temporary_register = new Map();
let current_temporary_float_register = new Map();
let current_temporary_register64 = new Map();

function stderr_writeln(str) {
    fs.writeSync(2, str + "\n", null, 'latin1');
}

// D exceptions that are not caught by the original (std.conv overflow etc.)
class DException extends Error {}

// to!int(long)
function to_int(value) {
    if (value < -2147483648n || value > 2147483647n) throw new DException("std.conv.ConvOverflowException: Conversion positive overflow");
    return Number(value);
}

// to!ubyte(long)
function to_ubyte(value) {
    if (value < 0n || value > 255n) throw new DException("std.conv.ConvOverflowException: Conversion overflow");
    return Number(value);
}

// cast(uint)long -> decimal string
function to_uint_string(value) {
    return BigInt.asUintN(32, value).toString();
}

function str_split_strip(str, delim) {
    const res = [];

    while (str !== "") {
        const nextpos = str.indexOf(delim);

        if (nextpos === -1) {
            res.push(str);
            str = "";
        } else {
            res.push(str.substring(0, nextpos).trimEnd());
            str = str.substring(nextpos + 1).trimStart();
        }
    }

    return res;
}

function add_instruction_to_list(instruction, inlined_instr) {
    let position = instruction.indexOf(' ');
    let instruction_name, variable_param;
    let params;

    if (position >= 0) {
        instruction_name = instruction.substring(0, position);
        instruction = instruction.substring(position + 1).trim();

        position = instruction.indexOf('[');
        if (position >= 0) {
            variable_param = instruction.substring(position + 1).trim();
            instruction = instruction.substring(0, position).trim();
        } else {
            variable_param = "";
        }

        params = str_split_strip(instruction, ',');

        if (variable_param !== "") {
            variable_param = variable_param.substring(0, variable_param.length - 1).trim();
        }
    } else {
        instruction_name = instruction;
        params = [];
        variable_param = "";
    }

    const newinstruction = {
        name: instruction_name,
        params: params,
        params2: [],
        variable_params: variable_param,
        variable_params2: new Set(),
        inlined_instr: inlined_instr
    };

    for (let i = 0; i < newinstruction.params.length; i++) {
        const params2 = str_split_strip(newinstruction.params[i], '/');
        newinstruction.params2.push(new Set(params2));
    }

    if (variable_param !== "") {
        const variable_params2 = str_split_strip(variable_param, '/');
        for (const param of variable_params2) {
            newinstruction.variable_params2.add(param);
        }
    }

    instructions_list.set(instruction_name, newinstruction);
}

function initialize() {
    for (const register of registers_base_list) {
        registers_list.set(register, true);
    }
    for (let i = num_regs_valid; i < num_regs; i++) {
        registers_list.set(registers_base_list[i], false);
    }

    for (let i = 0; i < num_regs; i++) {
        register_numbers_str.set(registers_base_list[i], String(i));
    }

    for (let i = 0; i < num_regs64; i++) {
        register64_numbers_str.set(registers64_base_list[i], String(i + regs64_start_num));
    }

    for (let i = num_regs; i < registers_base_list.length; i++) {
        temp_regs_list.set(registers_base_list[i], true);
    }

    for (const keyword of keywords_base_list) {
        keywords_list.set(keyword, true);
    }

    for (const instruction of instructions_base_list) {
        add_instruction_to_list(instruction, false);
    }
    if (inline_idiv_instr) {
        for (const instruction of instructions_idiv_list) {
            add_instruction_to_list(instruction, true);
        }
    }
    if (inline_float_instr) {
        for (const instruction of instructions_float_list) {
            add_instruction_to_list(instruction, true);
        }
    }
    if (inline_float2_instr) {
        for (const instruction of instructions_float2_list) {
            add_instruction_to_list(instruction, true);
        }
    }

    used_ctlz_intrinsics = false;
    used_bswap_intrinsics = false;
    used_sqrt_intrinsics = false;
    used_sin_intrinsics = false;
    used_cos_intrinsics = false;
    used_tan_intrinsics = false;
    used_log_intrinsics = false;
    used_log10_intrinsics = false;
    used_fabs_intrinsics = false;
    used_round_intrinsics = false;
    used_pow_intrinsics = false;
    used_log2_intrinsics = false;
    create_ctor_function = false;
}

// File.open: the whole file is read as latin1 (one char per byte) and lines
// are cut out of it on demand
function open_input_file(fullpath) {
    return { content: fs.readFileSync(fullpath, 'latin1'), pos: 0 };
}

function read_next_line() {
    while (file_input_level >= 0) {
        const entry = file_input_stack[file_input_level];
        let buf;

        if (entry.ismacro) {
            const curmacro = macro_list.get(entry.name);

            if (entry.linenum >= curmacro.lines.length) {
                entry.params = [];
                file_input_level--;
                continue;
            }

            buf = curmacro.lines[entry.linenum];

            for (let i = 0; i < curmacro.index.length; i++) {
                const index = curmacro.index[i];
                const from = "\\" + curmacro.params[index];

                if (buf.indexOf(from) !== -1) {
                    buf = buf.split(from).join(entry.params[index]);
                }
            }
        } else {
            const fd = entry.fd;
            const content = fd.content;

            if (fd.pos >= content.length) {
                entry.fd = null;
                file_input_level--;
                continue;
            }

            let endpos = content.indexOf('\n', fd.pos);
            const startpos = fd.pos;
            if (endpos === -1) {
                endpos = content.length;
                fd.pos = endpos;
            } else {
                fd.pos = endpos + 1;
            }

            // remove return from end of the line
            while (endpos > startpos && content.charCodeAt(endpos - 1) === 13) {
                endpos--;
            }

            buf = content.substring(startpos, endpos);
        }

        entry.linenum++;
        const orig = buf;

        let position = buf.indexOf(';');
        if (position >= 0) {
            buf = buf.substring(0, position);
        }

        buf = buf.trim();
        if (buf.indexOf('\t') !== -1) {
            // detab(1)
            buf = buf.split('\t').join(' ');
        }

        let word, params, param1;

        position = buf.indexOf(' ');
        if (position >= 0) {
            word = buf.substring(0, position);
            buf = buf.substring(position + 1).trimStart();

            params = buf;

            position = buf.indexOf(' ');
            if (position >= 0) {
                param1 = buf.substring(0, position);
            } else {
                param1 = buf;
            }
        } else {
            word = buf;
            params = "";
            param1 = "";
        }

        // a new object for every line: D copies input_line_struct by value
        current_line = { orig: orig, word: word, params: params, param1: param1 };

        return;
    }

    end_of_input = true;
}

function write_error(error_string) {
    stderr_writeln(error_string);
    for (let i = file_input_level; i >= 0; i--) {
        stderr_writeln((file_input_stack[i].ismacro ? "Macro" : "File") + ": " + file_input_stack[i].name + " - Line: " + String(file_input_stack[i].linenum));
    }
}

function write_error2(error_string) {
    stderr_writeln(error_string);
    stderr_writeln("Procedure: " + current_proc);
}

function add_output_line(line) {
    output_lines.push(line);
    num_output_lines++;
}

function flush_output_lines() {
    if (output_lines.length !== 0) {
        output_chunks.push(Buffer.from(output_lines.join("\n") + "\n", 'latin1'));
        output_lines = [];
    }
}

// buildPath / absolutePath / exists helpers
function buildPath() {
    let res = "";
    for (let i = 0; i < arguments.length; i++) {
        const part = arguments[i];
        if (part === "") continue;
        if (res === "" || path.isAbsolute(part)) {
            res = part;
        } else {
            const last = res[res.length - 1];
            res = (last === '/' || last === '\\') ? res + part : res + path.sep + part;
        }
    }
    return res;
}

function absolutePath(p) {
    return path.resolve(p);
}

function exists(p) {
    return fs.existsSync(p);
}

function find_in_include_paths(name) {
    let fullpath = null;

    if (!path.isAbsolute(name)) {
        let p = buildPath(input_directory, name);
        if (exists(p)) {
            fullpath = absolutePath(p);
        } else {
            for (let i = 0; i < include_directories.length; i++) {
                if (path.isAbsolute(include_directories[i])) {
                    p = buildPath(include_directories[i], name);
                } else {
                    p = buildPath(input_directory, include_directories[i], name);
                }

                if (exists(p)) {
                    fullpath = absolutePath(p);
                    break;
                }
            }
        }
    }

    if (fullpath === null) {
        if (exists(name)) {
            fullpath = absolutePath(name);
        }
    }

    return fullpath;
}

function add_include_to_stack(include_name) {
    const fullpath = find_in_include_paths(include_name);

    if (fullpath === null) {
        write_error("Include not found: " + include_name);
        return false;
    }

    for (let i = file_input_level; i >= 0; i--) {
        if (!file_input_stack[i].ismacro && file_input_stack[i].fullpath === fullpath) {
            write_error("Recursive include: " + include_name);
            return false;
        }
    }

    file_input_level++;
    file_input_stack[file_input_level] = {
        ismacro: false,
        name: include_name,
        fullpath: fullpath,
        linenum: 0,
        fd: open_input_file(fullpath),
        params: []
    };

    return true;
}

function add_macro_to_stack(macro_name, params) {
    for (let i = file_input_level; i >= 0; i--) {
        if (file_input_stack[i].ismacro && file_input_stack[i].name === macro_name) {
            write_error("Recursive macro call: " + macro_name);
            return false;
        }
    }

    if (params.length !== macro_list.get(macro_name).params.length) {
        write_error("Wrong number of macro parameters: " + macro_name);
        return false;
    }

    file_input_level++;
    file_input_stack[file_input_level] = {
        ismacro: true,
        name: macro_name,
        fullpath: "",
        linenum: 0,
        fd: null,
        params: params
    };

    return true;
}

function get_current_params() {
    return str_split_strip(current_line.params, ',');
}

function get_current_params2() {
    const position = current_line.params.indexOf(' ');

    if (position >= 0) {
        return str_split_strip(current_line.params.substring(position + 1).trimStart(), ',');
    } else {
        return str_split_strip("", ',');
    }
}

function get_functions_params(params) {
    const func_params = [];

    for (let i = 0; i < params.length; i++) {
        if (params[i] === "$") {
            func_params.push({ name: "cpu", type: PT_Cpu });
        } else if (params[i] === "") {
            // D: params[i][0] on an empty string
            throw new DException("core.exception.ArrayIndexError: index [0] is out of bounds for array of length 0");
        } else if (params[i][0] === '*') {
            func_params.push({ name: params[i].substring(1).trimStart(), type: PT_Pointer });
        } else {
            func_params.push({ name: params[i], type: PT_Integer });
        }
    }

    return func_params;
}

function check_instruction_pass1(instr_line) {
    const instruction = instructions_list.get(instr_line.word);

    if (instruction.variable_params2.size === 0) {
        const params = str_split_strip(instr_line.params, ',');

        if (params.length !== instruction.params.length) {
            write_error("Wrong number of instruction parameters: " + instr_line.word);
            return false;
        }

        for (let i = 0; i < params.length; i++) {
            if (instruction.params[i] === "reg") {
                if (registers_list.get(params[i]) !== true) {
                    write_error("Wrong instruction parameter: " + instr_line.word + ": " + String(i));
                    return false;
                }
            }
        }

        switch (instr_line.word) {
            case "ctlz":
                used_ctlz_intrinsics = true;
                break;
            case "bswap":
                used_bswap_intrinsics = true;
                break;
            case "FSQRT_VOID":
                used_sqrt_intrinsics = true;
                break;
            case "FSIN_VOID":
                used_sin_intrinsics = true;
                break;
            case "FCOS_VOID":
                used_cos_intrinsics = true;
                break;
            case "FTAN_VOID":
                used_tan_intrinsics = true;
                break;
            case "FLOG_VOID":
                used_log_intrinsics = true;
                break;
            case "FLOG10_VOID":
                used_log10_intrinsics = true;
                break;
            case "FABS_VOID":
                used_fabs_intrinsics = true;
                break;
            case "FROUND_VOID":
                used_round_intrinsics = true;
                break;
            case "FPOW_VOID":
            case "FPOWR_VOID":
                used_pow_intrinsics = true;
                break;
            case "FYL2X_VOID":
                used_log2_intrinsics = true;
                break;
            default:
                break;
        }
    } else {
        if (instr_line.word === "call" && instruction.params.length === 1) {
            if (instr_line.params === "") {
                write_error("Missing call parameters");
                return false;
            }
        } else {
            write_error("Instruction error");
            return false;
        }
    }

    return true;
}

const re_hex_digits = /^[0-9a-fA-F]*$/;
const re_dec_number = /^[+-]?[0-9]+$/;

function is_number(str_num) {
    if (str_num.length > 2 && str_num.charCodeAt(0) === 48 && str_num.charCodeAt(1) === 120) {
        return re_hex_digits.test(str_num.substring(2));
    } else {
        // to!long(str_num) succeeds
        if (!re_dec_number.test(str_num)) return false;
        if (str_num.length <= 18) return true;
        const num = BigInt(str_num);
        return (num >= -9223372036854775808n && num <= 9223372036854775807n);
    }
}

// returns a BigInt holding the D long value
function get_number_value(str_num) {
    if (str_num.length > 2 && str_num.charCodeAt(0) === 48 && str_num.charCodeAt(1) === 120) {
        if (str_num.length <= 14) {
            return BigInt(parseInt(str_num.substring(2), 16));
        }
        // result = result * 16 + digit, wrapping in 64 bits
        return BigInt.asIntN(64, BigInt(str_num));
    } else {
        if (str_num.length <= 15) {
            return BigInt(Number(str_num));
        }
        const num = BigInt(str_num);
        if (num < -9223372036854775808n || num > 9223372036854775807n) throw new DException("std.conv.ConvOverflowException: Overflow in integral conversion");
        return num;
    }
}

function calculate_expr_value2(expr) {
    // returns the new value of the ref parameter or null (false)
    expr = expr.trim();

    if (expr === "") return null;

    let tokens = [];

    let last_delim = "";

    while (expr !== "") {
        let nextpos = -1;
        let next_delim = "";
        for (const c of "+-*&|^~") {
            const pos = expr.indexOf(c);
            if (pos !== -1) {
                if (nextpos === -1 || nextpos > pos) {
                    nextpos = pos;
                    next_delim = c;
                }
            }
        }

        const shlpos = expr.indexOf("<<");
        const shrpos = expr.indexOf(">>");
        let shiftpos;
        let shift_delim = "";
        if (shlpos !== -1) {
            if (shrpos !== -1) {
                if (shrpos < shlpos) {
                    shiftpos = shrpos;
                    shift_delim = ">>";
                } else {
                    shiftpos = shlpos;
                    shift_delim = "<<";
                }
            } else {
                shiftpos = shlpos;
                shift_delim = "<<";
            }
        } else {
            shiftpos = shrpos;
            if (shrpos !== -1) {
                shift_delim = ">>";
            }
        }

        if (last_delim !== "") {
            tokens.push([last_delim, ""]);
        }

        let expr_part;

        if (nextpos === -1 && shiftpos === -1) {
            expr_part = expr;
            expr = "";
            last_delim = "";
        } else if (shiftpos === -1 || (nextpos !== -1 && nextpos < shiftpos)) {
            expr_part = expr.substring(0, nextpos).trimEnd();
            expr = expr.substring(nextpos + 1).trimStart();
            last_delim = next_delim;
        } else {
            expr_part = expr.substring(0, shiftpos).trimEnd();
            expr = expr.substring(shiftpos + 2).trimStart();
            last_delim = shift_delim;
        }

        if (expr_part === "") {
            // ok
        } else if (is_number(expr_part)) {
            // ok
            tokens.push(["", expr_part]);
        } else {
            return null;
        }
    }

    if (last_delim !== "") {
        tokens.push([last_delim, ""]);
    }

    // unary ops
    for (let i = tokens.length - 1; i >= 0; i--) {
        const op = tokens[i][0];

        if (op === "") continue; // token is number
        if (op !== "~" && op !== "-") continue; // token is binary op

        if (i === tokens.length - 1) return null; // token is last token
        if (tokens[i + 1][0] !== "") return null; // next token is not a number

        if (op === "-" && i > 0 && tokens[i + 1][0] === "") continue; // token is binary op

        let value = get_number_value(tokens[i + 1][1]);

        if (op === "-") {
            value = BigInt.asIntN(64, -value);
        } else {
            value = ~value;
        }

        tokens = tokens.slice(0, i).concat([["", to_uint_string(value)]], tokens.slice(i + 2));
    }

    // binary ops
    const precedence = [
        ["*"],
        ["&", "|", "^"],
        ["<<", ">>"],
        ["+", "-"],
    ];
    for (const op_prec of precedence) {
        for (let i = tokens.length - 1; i >= 0; i--) {
            const op = tokens[i][0];

            if (op === "") continue; // token is number

            let op_found = false;
            for (const prec of op_prec) {
                if (op === prec) {
                    op_found = true;
                    break;
                }
            }
            if (!op_found) continue; // wrong op precedence

            if (i === tokens.length - 1) return null; // token is last token
            if (tokens[i + 1][0] !== "") return null; // next token is not a number

            if (i === 0) return null; // token is first token
            if (tokens[i - 1][0] !== "") return null; // previous token is not a number

            let value0 = get_number_value(tokens[i - 1][1]);
            const value1 = get_number_value(tokens[i + 1][1]);

            switch (op) {
                case "+":
                    value0 += value1;
                    break;
                case "-":
                    value0 -= value1;
                    break;
                case "*":
                    value0 *= value1;
                    break;
                case "&":
                    value0 &= value1;
                    break;
                case "|":
                    value0 |= value1;
                    break;
                case "^":
                    value0 ^= value1;
                    break;
                case "<<":
                    // D/x86-64: shift count of a long is taken modulo 64
                    value0 <<= (value1 & 63n);
                    break;
                case ">>":
                    value0 >>= (value1 & 63n);
                    break;
                default:
                    return null;
            }
            value0 = BigInt.asIntN(64, value0);

            tokens = tokens.slice(0, i - 1).concat([["", to_uint_string(value0)]], tokens.slice(i + 2));
            i--;
        }
    }

    if (tokens.length === 1 && tokens[0][0] === "") {
        const value = get_number_value(tokens[0][1]);
        return to_uint_string(value);
    }

    return null;
}

function calculate_expr_value(param) {
    // returns the new value of the ref parameter or null (false)
    while (true) {
        let position = param.indexOf(')');
        if (position >= 0) {
            const part3 = param.substring(position + 1);
            let part1 = param.substring(0, position);

            position = part1.lastIndexOf('(');
            if (position >= 0) {
                let part2 = part1.substring(position + 1);
                part1 = part1.substring(0, position);

                part2 = calculate_expr_value2(part2);
                if (part2 === null) {
                    return null;
                }

                param = part1 + " " + part2 + " " + part3;
            } else {
                return null;
            }
        } else {
            if (param.indexOf('(') >= 0) {
                return null;
            }

            break;
        }
    }

    return calculate_expr_value2(param);
}

function replace_defines_in_expr2(expr, used_defines) {
    // returns the out parameter res or null (false)
    let last_delim = "";
    let res = "";

    while (expr !== "") {
        let nextpos = -1;
        let next_delim = "";
        for (const c of "+-*&|^~()") {
            const pos = expr.indexOf(c);
            if (pos !== -1) {
                if (nextpos === -1 || nextpos > pos) {
                    nextpos = pos;
                    next_delim = c;
                }
            }
        }

        const shlpos = expr.indexOf("<<");
        const shrpos = expr.indexOf(">>");
        let shiftpos;
        let shift_delim = "";
        if (shlpos !== -1) {
            if (shrpos !== -1) {
                if (shrpos < shlpos) {
                    shiftpos = shrpos;
                    shift_delim = ">>";
                } else {
                    shiftpos = shlpos;
                    shift_delim = "<<";
                }
            } else {
                shiftpos = shlpos;
                shift_delim = "<<";
            }
        } else {
            shiftpos = shrpos;
            if (shrpos !== -1) {
                shift_delim = ">>";
            }
        }

        res = res + last_delim;

        let expr_part;

        if (nextpos === -1 && shiftpos === -1) {
            expr_part = expr;
            expr = "";
            last_delim = "";
        } else if (shiftpos === -1 || (nextpos !== -1 && nextpos < shiftpos)) {
            expr_part = expr.substring(0, nextpos).trimEnd();
            expr = expr.substring(nextpos + 1).trimStart();
            last_delim = next_delim;
        } else {
            expr_part = expr.substring(0, shiftpos).trimEnd();
            expr = expr.substring(shiftpos + 2).trimStart();
            last_delim = shift_delim;
        }

        if (expr_part === "") {
            // ok
        } else if (is_number(expr_part)) {
            // ok
            res = res + expr_part;
        } else if (define_list.has(expr_part)) {
            for (let i = 0; i < used_defines.length; i++) {
                if (expr_part === used_defines[i]) {
                    stderr_writeln("Recursive define: " + expr_part);
                    return null;
                }
            }

            const used_defines2 = used_defines.slice();
            used_defines2.push(expr_part);

            const expr_part2 = replace_defines_in_expr2(define_list.get(expr_part), used_defines2);
            if (expr_part2 === null) {
                return null;
            }

            // ok
            res = res + expr_part2;
        } else {
            return null;
        }
    }

    res = res + last_delim;

    return res;
}

function replace_defines_in_expr(param) {
    // returns the new value of the ref parameter or null (false)
    return replace_defines_in_expr2(param, []);
}

function is_temporary_register(reg) {
    return temp_regs_list.has(reg);
}

function get_new_temporary_register() {
    temporary_register_index++;
    return "%" + temporary_register_index;
}

function get_new_label() {
    label_index++;
    return "l_" + label_index;
}

function get_load_type(type) {
    if (old_bitcode) {
        return type + "*";
    } else {
        return type + ", " + type + "*";
    }
}

function get_reg64_value(name) {
    const regnumstr = register64_numbers_str.get(name);
    let reg;

    if (procedure_optimization_level >= 1) {
        const regnum = parseInt(regnumstr, 10) - regs64_start_num;

        if (register64_state[regnum] === RS_Empty) {
            register64_state[regnum] = RS_Read;

            const addr = get_new_temporary_register();
            reg = get_new_temporary_register();
            add_output_line(addr + " = getelementptr " + get_load_type("%_cpu") + " %cpu, i32 0, i32 " + regnumstr);
            add_output_line(reg + " = load " + get_load_type("i64") + " " + addr + ", align 8");

            if (procedure_optimization_level >= 2) {
                current_temporary_register64.set(name, reg);
            } else {
                add_output_line("store i64 " + reg + ", i64* %" + name + ", align 8");
            }
        } else {
            if (procedure_optimization_level >= 2) {
                reg = current_temporary_register64.get(name);
            } else {
                reg = get_new_temporary_register();
                add_output_line(reg + " = load " + get_load_type("i64") + " %" + name + ", align 8");
            }
        }
    } else {
        const addr = get_new_temporary_register();
        reg = get_new_temporary_register();
        add_output_line(addr + " = getelementptr " + get_load_type("%_cpu") + " %cpu, i32 0, i32 " + regnumstr);
        add_output_line(reg + " = load " + get_load_type("i64") + " " + addr + ", align 8");
    }

    return reg;
}

function get_int32_to_ptr(value, ptrtype = "i8", nullable_pointer = false) {
    if (pointers_with_offset) {
        const ptrofs = get_reg64_value("ptrofs");
        const addr1 = get_new_temporary_register();
        const addr2 = get_new_temporary_register();
        const addr3 = get_new_temporary_register();

        add_output_line(addr1 + " = zext i32 " + value + " to i64");
        add_output_line(addr2 + " = add i64 " + addr1 + ", " + ptrofs);
        add_output_line(addr3 + " = inttoptr i64 " + addr2 + " to " + ptrtype + "*");

        if (nullable_pointer) {
            const cond = get_new_temporary_register();
            const addr4 = get_new_temporary_register();

            add_output_line(cond + " = icmp eq i64 " + addr1 + ", 0");
            add_output_line(addr4 + " = select i1 " + cond + ", " + ptrtype + "* null, " + ptrtype + "* " + addr3);

            return addr4;
        } else {
            return addr3;
        }
    } else {
        const addr = get_new_temporary_register();

        add_output_line(addr + " = inttoptr i32 " + value + " to " + ptrtype + "*");

        return addr;
    }
}

function get_addr_to_int32(value, ptrtype = "i8", nullable_pointer = false) {
    if (pointers_with_offset) {
        const ptrofs = get_reg64_value("ptrofs");
        const addr1 = get_new_temporary_register();
        const addr2 = get_new_temporary_register();
        const addr3 = get_new_temporary_register();

        add_output_line(addr1 + " = ptrtoint " + ptrtype + "* " + value + " to i64");
        add_output_line(addr2 + " = sub i64 " + addr1 + ", " + ptrofs);
        add_output_line(addr3 + " = trunc i64 " + addr2 + " to i32");

        if (nullable_pointer) {
            const cond = get_new_temporary_register();
            const addr4 = get_new_temporary_register();

            add_output_line(cond + " = icmp eq i64 " + addr1 + ", 0");
            add_output_line(addr4 + " = select i1 " + cond + ", i32 0, i32 " + addr3);

            return addr4;
        } else {
            return addr3;
        }
    } else {
        return "ptrtoint (" + ptrtype + "* " + value + " to i32)";
    }
}

function get_parameter_read_value(param, as_pointer = false, nullable_pointer = false) {
    switch (param.type) {
        case "reg": {
            let reg;

            if (is_temporary_register(param.value)) {
                if (procedure_optimization_level >= 2) {
                    if (current_temporary_register.has(param.value)) {
                        reg = current_temporary_register.get(param.value);
                    } else {
                        write_error2("Using uninitialized register: " + param.value);
                        return "error";
                    }
                } else {
                    reg = get_new_temporary_register();
                    add_output_line(reg + " = load " + get_load_type("i32") + " %" + param.value + ", align 4");
                }
            } else {
                const regnumstr = register_numbers_str.get(param.value);

                if (procedure_optimization_level >= 1) {
                    const regnum = parseInt(regnumstr, 10);

                    if (register_state[regnum] === RS_Empty) {
                        register_state[regnum] = RS_Read;

                        const addr = get_new_temporary_register();
                        reg = get_new_temporary_register();
                        add_output_line(addr + " = getelementptr " + get_load_type("%_cpu") + " %cpu, i32 0, i32 " + regnumstr);
                        add_output_line(reg + " = load " + get_load_type("i32") + " " + addr + ", align 4");

                        if (procedure_optimization_level >= 2) {
                            current_temporary_register.set(param.value, reg);
                        } else {
                            add_output_line("store i32 " + reg + ", i32* %" + param.value + ", align 4");
                        }
                    } else {
                        if (procedure_optimization_level >= 2) {
                            reg = current_temporary_register.get(param.value);
                        } else {
                            reg = get_new_temporary_register();
                            add_output_line(reg + " = load " + get_load_type("i32") + " %" + param.value + ", align 4");
                        }
                    }
                } else {
                    const addr = get_new_temporary_register();
                    reg = get_new_temporary_register();
                    add_output_line(addr + " = getelementptr " + get_load_type("%_cpu") + " %cpu, i32 0, i32 " + regnumstr);
                    add_output_line(reg + " = load " + get_load_type("i32") + " " + addr + ", align 4");
                }
            }

            if (as_pointer) {
                return get_int32_to_ptr(reg, "i8", nullable_pointer);
            } else {
                return reg;
            }
        }
        case "externaddr":
            if (!position_independent_code || extern_list.has(param.value) || dlabel_list.get(param.value).isglobal) {
                if (param.ivalue === 0) {
                    if (as_pointer) {
                        return "@" + param.value;
                    } else {
                        return get_addr_to_int32("@" + param.value);
                    }
                } else {
                    if (as_pointer) {
                        return "getelementptr (" + get_load_type("i8") + " @" + param.value + ", i32 " + param.ivalue + ")";
                    } else {
                        return get_addr_to_int32("getelementptr (" + get_load_type("i8") + " @" + param.value + ", i32 " + param.ivalue + ")");
                    }
                }
            } else {
                const addrlabel = dlabel_list.get(param.value);

                if (as_pointer) {
                    return "getelementptr (" + get_load_type("i8") + " bitcast (%_" + addrlabel.dataseg_name + "* @" + addrlabel.dataseg_name + " to i8*), i32 " + ((addrlabel.offset + param.ivalue) | 0) + ")";
                } else {
                    return get_addr_to_int32("getelementptr (" + get_load_type("i8") + " bitcast (%_" + addrlabel.dataseg_name + "* @" + addrlabel.dataseg_name + " to i8*), i32 " + ((addrlabel.offset + param.ivalue) | 0) + ")");
                }
            }
        case "procaddr":
            if (as_pointer) {
                return "bitcast (" + ((no_tail_calls) ? "i8*" : "void") + "(%_cpu*)* @" + param.value + " to i8*)";
            } else {
                return get_addr_to_int32("@" + param.value, ((no_tail_calls) ? "i8*" : "void") + "(%_cpu*)");
            }
        default:
            if (as_pointer) {
                if (pointers_with_offset) {
                    return get_int32_to_ptr("(" + param.value + ")", "i8", nullable_pointer);
                } else {
                    return "inttoptr (i32 (" + param.value + ") to i8*)";
                }
            } else {
                return param.value;
            }
    }
}

function get_parameter_read_addr(param, ptrtype) {
    if (param.type === "externaddr") {
        if (!position_independent_code || extern_list.has(param.value) || dlabel_list.get(param.value).isglobal) {
            if (param.ivalue === 0) {
                if (ptrtype === "i8") {
                    return "@" + param.value;
                } else {
                    return "bitcast (i8* @" + param.value + " to " + ptrtype + "*)";
                }
            } else {
                if (ptrtype === "i8") {
                    return "getelementptr (" + get_load_type("i8") + " @" + param.value + ", i32 " + param.ivalue + ")";
                } else {
                    return "bitcast (i8* getelementptr (" + get_load_type("i8") + " @" + param.value + ", i32 " + param.ivalue + ") to " + ptrtype + "*)";
                }
            }
        } else {
            const addrlabel = dlabel_list.get(param.value);

            if (ptrtype === "i8") {
                return "getelementptr (" + get_load_type("i8") + " bitcast (%_" + addrlabel.dataseg_name + "* @" + addrlabel.dataseg_name + " to i8*), i32 " + ((addrlabel.offset + param.ivalue) | 0) + ")";
            } else {
                return "bitcast (i8* getelementptr (" + get_load_type("i8") + " bitcast (%_" + addrlabel.dataseg_name + "* @" + addrlabel.dataseg_name + " to i8*), i32 " + ((addrlabel.offset + param.ivalue) | 0) + ") to " + ptrtype + "*)";
            }
        }
    } else {
        const reg = get_parameter_read_value(param);
        return get_int32_to_ptr(reg, ptrtype);
    }
}

function store_temporary_register_to_reg(temp_reg, reg, last_reg_write) {
    if (is_temporary_register(reg)) {
        if (procedure_optimization_level >= 2) {
            current_temporary_register.set(reg, temp_reg);
        } else {
            add_output_line("store i32 " + temp_reg + ", i32* %" + reg + ", align 4");
        }
    } else {
        const regnumstr = register_numbers_str.get(reg);

        if (procedure_optimization_level >= 1) {
            const regnum = parseInt(regnumstr, 10);

            register_state[regnum] = RS_Write;
            if (procedure_optimization_level >= 2) {
                current_temporary_register.set(reg, temp_reg);
            } else {
                add_output_line("store i32 " + temp_reg + ", i32* %" + reg + ", align 4");
            }

            if (last_reg_write) {
                register_state[regnum] = RS_Read;

                const addr = get_new_temporary_register();
                add_output_line(addr + " = getelementptr " + get_load_type("%_cpu") + " %cpu, i32 0, i32 " + regnumstr);
                add_output_line("store i32 " + temp_reg + ", i32* " + addr + ", align 4");
            }
        } else {
            const addr = get_new_temporary_register();
            add_output_line(addr + " = getelementptr " + get_load_type("%_cpu") + " %cpu, i32 0, i32 " + regnumstr);
            add_output_line("store i32 " + temp_reg + ", i32* " + addr + ", align 4");
        }
    }
}

function get_float_reg_addr(top, index) {
    let addr;

    if (index === 0) {
        addr = get_new_temporary_register();

        add_output_line(addr + " = getelementptr " + get_load_type("%_cpu") + " %cpu, i32 0, i32 12, i32 " + top);
    } else {
        const tmp1 = get_new_temporary_register();
        const tmp2 = get_new_temporary_register();
        addr = get_new_temporary_register();

        add_output_line(tmp1 + " = add i32 " + top + ", " + index);
        add_output_line(tmp2 + " = and i32 " + tmp1 + ", 7");
        add_output_line(addr + " = getelementptr " + get_load_type("%_cpu") + " %cpu, i32 0, i32 12, i32 " + tmp2);
    }

    return addr;
}

function get_float_reg_value(top, index, float_stack_top) {
    let reg;

    if (procedure_optimization_level >= 1) {
        const stack_index = (index + float_stack_top) & 7;

        if (float_reg_state[stack_index] === RS_Empty) {
            float_reg_state[stack_index] = RS_Read;

            const addr = get_float_reg_addr(top, index);
            reg = get_new_temporary_register();
            add_output_line(reg + " = load " + get_load_type("double") + " " + addr + ", align 4");

            if (procedure_optimization_level >= 2) {
                current_temporary_float_register.set(stack_index, reg);
            } else {
                add_output_line("store double " + reg + ", double* %st" + stack_index + ", align 8");
            }
        } else {
            if (procedure_optimization_level >= 2) {
                reg = current_temporary_float_register.get(stack_index);
            } else {
                reg = get_new_temporary_register();
                add_output_line(reg + " = load " + get_load_type("double") + " %st" + stack_index + ", align 8");
            }
        }
    } else {
        const addr = get_float_reg_addr(top, index);
        reg = get_new_temporary_register();

        add_output_line(reg + " = load " + get_load_type("double") + " " + addr + ", align 4");
    }

    return reg;
}

function store_temporary_register_to_float_reg(temp_reg, top, index, float_stack_top, last_float_reg_write) {
    if (procedure_optimization_level >= 1) {
        const stack_index = (index + float_stack_top) & 7;

        float_reg_state[stack_index] = RS_Write;
        if (procedure_optimization_level >= 2) {
            current_temporary_float_register.set(stack_index, temp_reg);
        } else {
            add_output_line("store double " + temp_reg + ", double* %st" + stack_index + ", align 8");
        }

        if (last_float_reg_write) {
            float_reg_state[stack_index] = RS_Read;

            const addr = get_float_reg_addr(top, index);

            add_output_line("store double " + temp_reg + ", double* " + addr + ", align 4");
        }
    } else {
        const addr = get_float_reg_addr(top, index);

        add_output_line("store double " + temp_reg + ", double* " + addr + ", align 4");
    }
}

function increase_float_stack_top(top, value, last_reg_write, float_stack_top) {
    if (procedure_optimization_level >= 1) {
        for (let i = 1; i <= value; i++) {
            float_reg_state[(float_stack_top + i - 1) & 7] = RS_Empty;
        }
    }

    const tmp = get_new_temporary_register();
    const dst = get_new_temporary_register();

    add_output_line(tmp + " = add i32 " + top + ", " + value);
    add_output_line(dst + " = and i32 " + tmp + ", 7");
    store_temporary_register_to_reg(dst, "st_top", last_reg_write);
}

function binary_float_instr(instr, paramtype, reverse_param, reverse_result, pop, paramvals0, last_reg_write0, last_reg_write1, float_stack_top, last_float_reg_write0) {
    const top = get_parameter_read_value(param_struct("reg", "st_top"));
    const src1 = get_float_reg_value(top, 0, float_stack_top);

    let src2, isrc;
    let index;
    switch (paramtype) {
        case 1: // INT32 reg/const
            index = 0;
            isrc = get_parameter_read_value(paramvals0);
            src2 = get_new_temporary_register();
            add_output_line(src2 + " = sitofp i32 " + isrc + " to double");
            break;
        case 2: { // FLOAT reg/const
            index = 0;
            isrc = get_parameter_read_value(paramvals0);
            const tmp = get_new_temporary_register();
            src2 = get_new_temporary_register();
            add_output_line(tmp + " = bitcast i32 " + isrc + " to float");
            add_output_line(src2 + " = fpext float " + tmp + " to double");
            break;
        }
        default:
            index = paramvals0.ivalue;
            src2 = get_float_reg_value(top, index, float_stack_top);
            break;
    }

    const dst = get_new_temporary_register();

    add_output_line(dst + " = " + instr + " double " + (reverse_param ? src2 : src1) + ", " + (reverse_param ? src1 : src2));

    store_temporary_register_to_float_reg(dst, top, (reverse_result ? index : 0), float_stack_top, last_float_reg_write0);

    if (pop) {
        increase_float_stack_top(top, 1, last_reg_write1, float_stack_top);
    }

    store_temporary_register_to_reg("0", "st_sw_cond", last_reg_write0);
}

function compare_float_instr(paramtype, pop, paramvals0, last_reg_write0, last_reg_write1, float_stack_top) {
    const top = get_parameter_read_value(param_struct("reg", "st_top"));
    const src1 = get_float_reg_value(top, 0, float_stack_top);

    let src2, isrc;
    switch (paramtype) {
        case 2: { // FLOAT reg/const
            isrc = get_parameter_read_value(paramvals0);
            const tmp1 = get_new_temporary_register();
            src2 = get_new_temporary_register();
            add_output_line(tmp1 + " = bitcast i32 " + isrc + " to float");
            add_output_line(src2 + " = fpext float " + tmp1 + " to double");
            break;
        }
        default: {
            const index = paramvals0.ivalue;
            src2 = get_float_reg_value(top, index, float_stack_top);
            break;
        }
    }

    const tmp2 = get_new_temporary_register();
    const tmp3 = get_new_temporary_register();
    const tmp4 = get_new_temporary_register();
    const dst = get_new_temporary_register();

    add_output_line(tmp2 + " = fcmp olt double " + src1 + ", " + src2);
    add_output_line(tmp3 + " = fcmp oeq double " + src1 + ", " + src2);
    add_output_line(tmp4 + " = select i1 " + tmp3 + ", i32 " + String(0x4000) + ", i32 0");
    add_output_line(dst + " = select i1 " + tmp2 + ", i32 " + String(0x0100) + ", i32 " + tmp4);

    store_temporary_register_to_reg(dst, "st_sw_cond", last_reg_write0);

    if (pop > 0) {
        increase_float_stack_top(top, pop, last_reg_write1, float_stack_top);
    }
}

function writeback_register(regnum) {
    let reg;

    if (procedure_optimization_level >= 2) {
        reg = current_temporary_register.get(registers_base_list[regnum]);
    } else {
        reg = get_new_temporary_register();
        add_output_line(reg + " = load " + get_load_type("i32") + " %" + registers_base_list[regnum] + ", align 4");
    }

    const addr = get_new_temporary_register();
    add_output_line(addr + " = getelementptr " + get_load_type("%_cpu") + " %cpu, i32 0, i32 " + regnum);
    add_output_line("store i32 " + reg + ", i32* " + addr + ", align 4");

    register_state[regnum] = RS_Read;
}

function writeback_registers() {
    for (let i = 0; i < num_regs; i++) {
        if (register_state[i] === RS_Write) {
            writeback_register(i);
        }
    }
}

function writeback_float_register(stack_index, top, float_stack_top) {
    let reg;

    if (procedure_optimization_level >= 2) {
        reg = current_temporary_float_register.get(stack_index);
    } else {
        reg = get_new_temporary_register();
        add_output_line(reg + " = load " + get_load_type("double") + " %st" + stack_index + ", align 8");
    }

    const addr = get_float_reg_addr(top, (stack_index + 8 - float_stack_top) & 7);

    add_output_line("store double " + reg + ", double* " + addr + ", align 4");

    float_reg_state[stack_index] = RS_Read;
}

function writeback_float_registers(float_stack_top) {
    let top = "";

    for (let i = 0; i < num_float_regs; i++) {
        if (float_reg_state[i] === RS_Write) {
            if (top === "") {
                top = get_parameter_read_value(param_struct("reg", "st_top"));
            }
            writeback_float_register(i, top, float_stack_top);
        }
    }
}

function process_proc_body(proc_name) {
// todo: optimize access to x86 regs
    current_proc = proc_name;
    const curproc = proc_list.get(proc_name);
    let is_inside_if = false;
    let is_static_if = false, static_if_result = false, if_contains_call = false;
    let current_float_stack_top, if_float_stack_top = 0;
    let endif_label = "";
    const proc_instr_info = [];
    let if_reg_state = new Array(num_regs).fill(RS_Empty);
    let if_float_reg_state = new Array(num_float_regs).fill(RS_Empty);
    let if_reg64_state = new Array(num_regs64).fill(RS_Empty);
    const used_reg_list = new Set();
    const used_float_reg_list = new Set();
    const used_reg64_list = new Set();
    const lines = curproc.lines;
    const numlines = lines.length;

    if (numlines === 0) {
        write_error2("Empty procedure");
        return false;
    }

    procedure_optimization_level = global_optimization_level;

/* ****************************************************************** */
/* analyze / check pass */

    current_float_stack_top = 0;

    if (pointers_with_offset) {
        used_reg64_list.add("ptrofs");
    }

    for (let linenum = 0; linenum < numlines; linenum++) {
        current_line = lines[linenum];
        const instruction = instructions_list.get(current_line.word);
        const word = current_line.word;

        const info = {
            is_valid: true,
            is_inside_if: false,
            func_has_return_value: false,
            if_contains_call: false,
            if_changes_st_top: false,
            float_stack_top: current_float_stack_top,
            write_reg: ["", "", ""],
            write_float_reg: [-1, -1],
            last_reg_write: [false, false, false],
            last_float_reg_write: [false, false],
            params: []
        };
        proc_instr_info.push(info);

        let params;

        if (instruction.variable_params2.size !== 0) {
            if (word === "call" && instruction.params.length === 1) {
                if (!func_list.has(current_line.param1)) {
                    write_error2("Function not found: " + current_line.param1);
                    return false;
                }

                const func = func_list.get(current_line.param1);

                info.func_has_return_value = func.has_return_value;

                params = get_current_params2();

                if (params.length !== func.params.length) {
                    write_error2("Wrong number of function parameters: " + current_line.orig);
                    return false;
                }

                for (let i = 0; i < params.length; i++) {
                    if (func.params[i].type === PT_Cpu) {
                        if (params[i] !== "$") {
                            write_error2("Expecting $ in function parameters: " + current_line.orig);
                            return false;
                        }
                    } else {
                        if (params[i] === "$") {
                            write_error2("Unexpected $ in function parameters: " + current_line.orig);
                            return false;
                        }
                    }
                }
            } else {
                write_error2("Instruction error: " + current_line.orig);
                return false;
            }
        } else {
            params = get_current_params();
        }

        const paramvals = new Array(params.length);

        // get parameters type and value
        for (let i = 0; i < params.length; i++) {
            const parami = params[i];

            if (parami === "$") {
                paramvals[i] = param_struct("$", "%cpu");
                continue;
            }

            if (registers_list.has(parami)) {
                paramvals[i] = param_struct("reg", parami);

                // update list of used registers in procedure
                used_reg_list.add(parami);

                continue;
            }

            if (func_list.has(parami)) {
                paramvals[i] = param_struct("funcaddr", func_list.get(parami).real_name);
                continue;
            }

            const position = parami.indexOf('[');
            if (position >= 0) {
                let displacement = parami.substring(position + 1).trim();
                if (displacement.length > 0 && displacement[displacement.length - 1] === ']') {
                    displacement = displacement.substring(0, displacement.length - 1).trim();
                    let param_base = parami.substring(0, position).trim();

                    if (define_list.has(param_base)) {
                        param_base = define_list.get(param_base);
                    }

                    if (extern_list.has(param_base) || dlabel_list.has(param_base)) {
                        displacement = replace_defines_in_expr(displacement);
                        if (displacement !== null) {
                            displacement = calculate_expr_value(displacement);
                            if (displacement !== null) {
                                paramvals[i] = param_struct("externaddr", param_base, Number(displacement) | 0);
                                continue;
                            }
                        }
                    }
                }
            }

            let param;
            if (define_list.has(parami)) {
                param = define_list.get(parami);
            } else {
                param = parami;
            }

            if (extern_list.has(param) || dlabel_list.has(param)) {
                paramvals[i] = param_struct("externaddr", param, 0);
                continue;
            }

            if (proc_list.has(param)) {
                paramvals[i] = param_struct("procaddr", param);
                continue;
            }

            param = replace_defines_in_expr(param);
            if (param !== null) {
                param = calculate_expr_value(param);
                if (param !== null) {
                    paramvals[i] = param_struct("const", param, Number(param) | 0);
                    continue;
                }
            }

            write_error2("Unknown instruction parameter: " + current_line.orig);
            return false;
        }

        // check parameters type
        if (instruction.variable_params2.size !== 0) {
            for (let i = 0; i < paramvals.length; i++) {
                if (!instruction.variable_params2.has(paramvals[i].type)) {
                    write_error2("Wrong instruction parameter type: " + current_line.orig);
                    return false;
                }
            }
        } else {
            for (let i = 0; i < paramvals.length; i++) {
                if (!instruction.params2[i].has(paramvals[i].type)) {
                    write_error2("Wrong instruction parameter type: " + current_line.orig);
                    return false;
                }
            }
        }

        info.params = paramvals;

        if (is_inside_if) {
            if (is_static_if) {
                if (!static_if_result) {
                    info.is_valid = false;
                }
            } else {
                info.is_inside_if = true;
            }
        }

        switch (word) {
            case "mov": // mov reg, reg/const/addr
                info.write_reg[0] = paramvals[0].value;
                break;
            case "add":  // add  reg, reg, reg/const
            case "sub":  // sub  reg, reg/const, reg/const
            case "shl":  // shl  reg, reg, reg/const
            case "lshr": // lshr reg, reg, reg/const
            case "ashr": // ashr reg, reg, reg/const
            case "and":  // and  reg, reg, reg/const
            case "or":   // or   reg, reg, reg/const
            case "xor":  // xor  reg, reg, reg/const
            case "mul":  // mul  reg, reg, reg/const
                info.write_reg[0] = paramvals[0].value;
                break;
            case "load": // load reg, reg/addr, const
                info.write_reg[0] = paramvals[0].value;
                break;
            case "load8s": // load8s reg, reg/addr, const
            case "load8z": // load8z reg, reg/addr, const
            case "load16s": // load16s reg, reg/addr, const
            case "load16z": // load16z reg, reg/addr, const
                info.write_reg[0] = paramvals[0].value;
                break;
            case "store": // store reg/const/addr, reg/addr, const
                break;
            case "store8":  // store8 reg/const, reg/addr, const
            case "store16": // store16 reg/const, reg/addr, const
                break;
            case "ext8s":  // ext8s reg, reg
            case "ext16s": // ext16s reg, reg
                info.write_reg[0] = paramvals[0].value;
                break;
            case "ins16": // ins16 reg, reg, reg
            case "ins8ll": // ins8ll reg, reg, reg
                info.write_reg[0] = paramvals[0].value;
                break;
            case "ins8lh": // ins8lh reg, reg, reg
            case "ins8hl": // ins8hl reg, reg, reg
                info.write_reg[0] = paramvals[0].value;
                break;
            case "ins8hh": // ins8hh reg, reg, reg
                info.write_reg[0] = paramvals[0].value;
                break;
            case "tcall": // tcall reg/addr
                if (linenum + 1 !== numlines) {
                    write_error2("Instructions after tcall: " + current_line.orig);
                    return false;
                }
                break;
            case "ctcallz": // ctcallz reg, addr
            case "ctcallnz": // ctcallnz reg, addr
                if (linenum + 2 !== numlines || lines[linenum + 1].word !== "tcall") {
                    write_error2("Instructions after ctcall: " + current_line.orig);
                    return false;
                }
                break;
            case "cmovz": // cmovz reg, reg, reg/const, reg/const
                info.write_reg[0] = paramvals[1].value;
                break;
            case "cmoveq":  // cmoveq reg, reg/const, reg, reg/const, reg/const
            case "cmovult": // cmovult reg, reg/const, reg, reg/const, reg/const
            case "cmovugt": // cmovugt reg, reg/const, reg, reg/const, reg/const
            case "cmovslt": // cmovslt reg, reg/const, reg, reg/const, reg/const
            case "cmovsgt": // cmovsgt reg, reg/const, reg, reg/const, reg/const
                info.write_reg[0] = paramvals[2].value;
                break;
            case "call": // call funcaddr [$/reg/const]
                if (info.func_has_return_value) {
                    info.write_reg[0] = "tmp0";
                }
                if (is_inside_if) {
                    if_contains_call = true;
                }
                break;
            case "imul": // imul reg, reg, reg, reg/const
            case "umul": // umul reg, reg, reg, reg/const
                info.write_reg[0] = paramvals[0].value;
                info.write_reg[1] = paramvals[1].value;
                break;
            case "ifz":  // ifz reg
            case "ifnz": // ifnz reg
                {
                    if (is_inside_if) {
                        write_error2("If inside if: " + current_line.orig);
                        return false;
                    }

                    is_inside_if = true;
                    is_static_if = false;
                    if_contains_call = false;
                    if_float_stack_top = current_float_stack_top;

                    if (procedure_optimization_level >= 1) {
                        if (linenum > 0 && lines[linenum - 1].word === "mov") {
                            const prev = proc_instr_info[linenum - 1];
                            if (prev.params[0].value === paramvals[0].value && prev.params[1].type === "const") {
                                is_static_if = true;
                                const value = prev.params[1].ivalue;

                                if (word === "ifz") {
                                    static_if_result = (value === 0);
                                } else {
                                    static_if_result = (value !== 0);
                                }
                            }
                        }

                        if (linenum > 1 && lines[linenum - 2].word === "mov" && lines[linenum - 1].word === "cmovslt") {
                            const prev2 = proc_instr_info[linenum - 2];
                            const prev1 = proc_instr_info[linenum - 1];
                            if (prev2.params[0].value === paramvals[0].value && prev2.params[1].type === "const") {
                                if (prev1.params[0].value === paramvals[0].value &&
                                    prev1.params[1].type === "const" &&
                                    prev1.params[2].value === paramvals[0].value &&
                                    prev1.params[3].type === "const" &&
                                    prev1.params[4].type === "const"
                                   ) {
                                    is_static_if = true;
                                    const value2 = prev2.params[1].ivalue;
                                    const value1 = prev1.params[1].ivalue;
                                    let value0;

                                    if (value2 < value1) {
                                        value0 = prev1.params[3].ivalue;
                                    } else {
                                        value0 = prev1.params[4].ivalue;
                                    }

                                    if (word === "ifz") {
                                        static_if_result = (value0 === 0);
                                    } else {
                                        static_if_result = (value0 !== 0);
                                    }
                                }
                            }
                        }
                    }

                    if (procedure_optimization_level > 1 && !is_static_if) {
                        procedure_optimization_level = 1;
                    }

                    if (is_static_if) {
                        info.is_valid = false;
                    }
                }
                break;
            case "endif":
                {
                    if (!is_inside_if) {
                        write_error2("Endif without if: " + current_line.orig);
                        return false;
                    }

                    is_inside_if = false;
                    info.is_inside_if = false;
                    info.if_contains_call = if_contains_call;
                    info.if_changes_st_top = (current_float_stack_top !== if_float_stack_top);

                    if (is_static_if) {
                        info.is_valid = false;

                        if (!static_if_result) {
                            current_float_stack_top = if_float_stack_top;
                        }
                    }
                }
                break;
            case "ctlz": // ctlz reg, reg
                info.write_reg[0] = paramvals[0].value;
                break;
            case "bswap": // bswap reg, reg
                info.write_reg[0] = paramvals[0].value;
                break;
            case "DIV_64_ZE": // DIV_64_ZE reg/const
            case "IDIV_64_SE": // IDIV_64_SE reg/const
                info.write_reg[0] = "eax";
                info.write_reg[1] = "edx";
                break;
            case "FLDCW_UINT16": // FLDCW_UINT16 reg/const
                info.write_reg[0] = "st_cw";
                break;
            case "FNSTCW_VOID":
                info.write_reg[0] = "tmp0";
                // update list of used registers in procedure
                used_reg_list.add("st_cw");
                break;
            case "FNSTSW_VOID":
                info.write_reg[0] = "tmp0";
                // update list of used registers in procedure
                used_reg_list.add("st_sw_cond");
                used_reg_list.add("st_top");
                break;
            case "FCHS_VOID":
            case "FIADD_INT32": // FIADD_INT32 reg/const
            case "FADD_FLOAT": // FADD_FLOAT reg/const
            case "FISUB_INT32": // FISUB_INT32 reg/const
            case "FISUBR_INT32": // FISUBR_INT32 reg/const
            case "FSUB_FLOAT": // FSUB_FLOAT reg/const
            case "FSUBR_FLOAT": // FSUBR_FLOAT reg/const
            case "FIMUL_INT32": // FIMUL_INT32 reg/const
            case "FMUL_FLOAT": // FMUL_FLOAT reg/const
            case "FDIV_FLOAT": // FDIV_FLOAT reg/const
            case "FDIVR_FLOAT": // FDIVR_FLOAT reg/const
            case "FIDIV_INT32": // FIDIV_INT32 reg/const
            case "FIDIVR_INT32": // FIDIVR_INT32 reg/const
            case "FSQRT_VOID":
            case "FSIN_VOID":
            case "FCOS_VOID":
            case "FLOG_VOID":
            case "FLOG10_VOID":
            case "FABS_VOID":
            case "FROUND_VOID":
                info.write_reg[0] = "st_sw_cond";
                info.write_float_reg[0] = current_float_stack_top;
                // update list of used registers in procedure
                used_reg_list.add("st_top");
                break;
            case "FTAN_VOID":
                info.write_reg[0] = "st_sw_cond";
                info.write_reg[1] = "st_top";
                info.write_float_reg[0] = current_float_stack_top;
                current_float_stack_top = (current_float_stack_top + 7) & 7;
                info.write_float_reg[1] = current_float_stack_top;
                break;
            case "FXCH_ST": // FXCH_ST const
                info.write_reg[0] = "st_sw_cond";
                info.write_float_reg[0] = current_float_stack_top;
                info.write_float_reg[1] = (current_float_stack_top + paramvals[0].ivalue) & 7;
                // update list of used registers in procedure
                used_reg_list.add("st_top");
                break;
            case "FST_ST": // FST_ST const
            case "FADD_TO_ST": // FADD_TO_ST const
            case "FSUB_TO_ST": // FSUB_TO_ST const
            case "FMUL_TO_ST": // FMUL_TO_ST const
            case "FDIV_TO_ST": // FDIV_TO_ST const
                info.write_reg[0] = "st_sw_cond";
                info.write_float_reg[0] = (current_float_stack_top + paramvals[0].ivalue) & 7;
                // update list of used registers in procedure
                used_reg_list.add("st_top");
                used_float_reg_list.add(current_float_stack_top);
                break;
            case "FADD_ST": // FADD_ST const
            case "FSUB_ST": // FSUB_ST const
            case "FSUBR_ST": // FSUBR_ST const
            case "FMUL_ST": // FMUL_ST const
            case "FDIV_ST": // FDIV_ST const
            case "FDIVR_ST": // FDIVR_ST const
                info.write_reg[0] = "st_sw_cond";
                info.write_float_reg[0] = current_float_stack_top;
                // update list of used registers in procedure
                used_reg_list.add("st_top");
                used_float_reg_list.add((current_float_stack_top + paramvals[0].ivalue) & 7);
                break;
            case "FCOM_FLOAT": // FCOM_FLOAT reg/const
                info.write_reg[0] = "st_sw_cond";
                // update list of used registers in procedure
                used_reg_list.add("st_top");
                used_float_reg_list.add(current_float_stack_top);
                break;
            case "FCOM_ST": // FCOM_ST const
            case "FUCOM_ST": // FUCOM_ST const
                info.write_reg[0] = "st_sw_cond";
                // update list of used registers in procedure
                used_reg_list.add("st_top");
                used_float_reg_list.add(current_float_stack_top);
                used_float_reg_list.add((current_float_stack_top + paramvals[0].ivalue) & 7);
                break;
            case "FILD_INT32": // FILD_INT32 reg/const
            case "FLD_FLOAT": // FLD_FLOAT reg/const
            case "FLD1_VOID":
            case "FLDLG2_VOID":
            case "FLDLN2_VOID":
            case "FLDZ_VOID":
                info.write_reg[0] = "st_sw_cond";
                info.write_reg[1] = "st_top";
                current_float_stack_top = (current_float_stack_top + 7) & 7;
                info.write_float_reg[0] = current_float_stack_top;
                break;
            case "FLD_ST": // FLD_ST const
                info.write_reg[0] = "st_sw_cond";
                info.write_reg[1] = "st_top";
                // update list of used registers in procedure
                used_float_reg_list.add((current_float_stack_top + paramvals[0].ivalue) & 7);

                current_float_stack_top = (current_float_stack_top + 7) & 7;
                info.write_float_reg[0] = current_float_stack_top;
                break;
            case "FSTP_ST": // FSTP_ST const
            case "FADDP_ST": // FADDP_ST const
            case "FSUBP_ST": // FSUBP_ST const
            case "FSUBRP_ST": // FSUBRP_ST const
            case "FMULP_ST": // FMULP_ST const
            case "FDIVP_ST": // FDIVP_ST const
            case "FDIVRP_ST": // FDIVRP_ST const
                info.write_reg[0] = "st_sw_cond";
                info.write_reg[1] = "st_top";
                info.write_float_reg[0] = (current_float_stack_top + paramvals[0].ivalue) & 7;
                // update list of used registers in procedure
                used_float_reg_list.add(current_float_stack_top);

                current_float_stack_top = (current_float_stack_top + 1) & 7;
                break;
            case "FCOMP_FLOAT": // FCOMP_FLOAT reg/const
                info.write_reg[0] = "st_sw_cond";
                info.write_reg[1] = "st_top";
                // update list of used registers in procedure
                used_float_reg_list.add(current_float_stack_top);

                current_float_stack_top = (current_float_stack_top + 1) & 7;
                break;
            case "FCOMP_ST": // FCOMP_ST const
            case "FUCOMP_ST": // FUCOMP_ST const
                info.write_reg[0] = "st_sw_cond";
                info.write_reg[1] = "st_top";
                // update list of used registers in procedure
                used_float_reg_list.add(current_float_stack_top);
                used_float_reg_list.add((current_float_stack_top + paramvals[0].ivalue) & 7);

                current_float_stack_top = (current_float_stack_top + 1) & 7;
                break;
            case "FMOD_VOID":
            case "FMODR_VOID":
            case "FPOW_VOID":
            case "FPOWR_VOID":
            case "FYL2X_VOID":
                info.write_reg[0] = "st_sw_cond";
                info.write_reg[1] = "st_top";
                info.write_float_reg[0] = (current_float_stack_top + 1) & 7;
                // update list of used registers in procedure
                used_float_reg_list.add(current_float_stack_top);

                current_float_stack_top = (current_float_stack_top + 1) & 7;
                break;
            case "FCOMPP_VOID":
            case "FUCOMPP_VOID":
                info.write_reg[0] = "st_sw_cond";
                info.write_reg[1] = "st_top";
                // update list of used registers in procedure
                used_float_reg_list.add(current_float_stack_top);
                used_float_reg_list.add((current_float_stack_top + 1) & 7);

                current_float_stack_top = (current_float_stack_top + 2) & 7;
                break;
            case "FST_FLOAT":
            case "FSTP_FLOAT":
                info.write_reg[0] = "st_sw_cond";
                info.write_reg[2] = "tmp0";
                // update list of used registers in procedure
                used_reg_list.add("st_top");
                used_float_reg_list.add(current_float_stack_top);

                if (word === "FSTP_FLOAT") {
                    info.write_reg[1] = "st_top";
                    current_float_stack_top = (current_float_stack_top + 1) & 7;
                }
                break;
            default:
                write_error2("Unhandled instruction: " + current_line.orig);
                return false;
        }

        // update list of used registers in procedure
        for (let i = 0; i <= 2; i++) {
            const reg = info.write_reg[i];

            if (reg !== "") {
                used_reg_list.add(reg);
            }
        }

        // update list of used float registers in procedure
        for (let i = 0; i <= 1; i++) {
            const reg = info.write_float_reg[i];

            if (reg >= 0) {
                used_float_reg_list.add(reg);
            }
        }
    }

    if (is_inside_if) {
        write_error2("Missing endif: " + current_line.orig);
        return false;
    }

/* ****************************************************************** */
/* optimization pass */

    if (procedure_optimization_level >= 1) {
        let if_changes_st_top = false;
        const last_reg_write = new Map();
        const last_float_reg_write = new Array(num_float_regs);

        for (const reg of registers_base_list) {
            last_reg_write.set(reg, true);
        }
        for (let i = 0; i < num_float_regs; i++) {
            last_float_reg_write[i] = true;
        }

        for (let linenum = numlines - 1; linenum >= 0; linenum--) {
            const info = proc_instr_info[linenum];
            if (!info.is_valid) continue;

            const instr_word = lines[linenum].word;
            const is_if_word = (instr_word === "ifz" || instr_word === "ifnz");

            if (is_inside_if) {
                if (is_if_word) {
                    is_inside_if = false;
                    info.if_contains_call = if_contains_call;
                    info.if_changes_st_top = if_changes_st_top;
                }
            } else {
                if (instr_word === "endif") {
                    is_inside_if = true;
                    if_contains_call = info.if_contains_call;
                    if_changes_st_top = info.if_changes_st_top;
                }
            }

            for (let i = 0; i <= 2; i++) {
                const reg = info.write_reg[i];

                if (reg !== "") {
                    if (last_reg_write.get(reg)) {
                        if (!info.is_inside_if) {
                            info.last_reg_write[i] = true;
                        }
                    }

                    last_reg_write.set(reg, false);
                }
            }
            for (let i = 0; i <= 1; i++) {
                const stack_index = info.write_float_reg[i];

                if (stack_index >= 0) {
                    if (last_float_reg_write[stack_index]) {
                        if (!info.is_inside_if) {
                            info.last_float_reg_write[i] = true;
                        }
                    }

                    last_float_reg_write[stack_index] = false;
                }
            }

            if (instr_word === "call" || (is_if_word && info.if_contains_call)) {
                for (const reg of registers_base_list) {
                    last_reg_write.set(reg, true);
                }
            }
            if (instr_word === "call" || (is_if_word && (info.if_contains_call || info.if_changes_st_top))) {
                for (let i = 0; i < num_float_regs; i++) {
                    last_float_reg_write[i] = true;
                }
            }
        }
    }

/* ****************************************************************** */
/* output pass */

    temporary_register_index = 0;
    label_index = 0;
    current_temporary_register = new Map(); // clear list
    current_temporary_float_register = new Map(); // clear list
    current_temporary_register64 = new Map(); // clear list

    if (procedure_optimization_level >= 1) {
        for (let i = 0; i < num_regs; i++) {
            register_state[i] = RS_Empty;
            if (procedure_optimization_level === 1 && used_reg_list.has(registers_base_list[i])) {
                add_output_line("%" + registers_base_list[i] + " = alloca i32, align 4");
            }
        }

        for (let i = 0; i < num_float_regs; i++) {
            float_reg_state[i] = RS_Empty;
            if (procedure_optimization_level === 1 && used_float_reg_list.has(i)) {
                add_output_line("%st" + i + " = alloca double, align 8");
            }
        }

        for (let i = 0; i < num_regs64; i++) {
            register64_state[i] = RS_Empty;
            if (procedure_optimization_level === 1 && used_reg64_list.has(registers64_base_list[i])) {
                add_output_line("%" + registers64_base_list[i] + " = alloca i64, align 8");
            }
        }
    }

    if (procedure_optimization_level <= 1) {
        for (let i = num_regs; i < registers_base_list.length; i++) {
            if (used_reg_list.has(registers_base_list[i])) {
                add_output_line("%" + registers_base_list[i] + " = alloca i32, align 4");
            }
        }
    }

    for (let linenum = 0; linenum < numlines; linenum++) {
        current_line = lines[linenum];
        const info = proc_instr_info[linenum];
        const word = current_line.word;

        add_output_line(";" + current_line.orig);
        if (!info.is_valid) continue;

        const paramvals = info.params;
        const last_reg_write = info.last_reg_write;
        const last_float_reg_write = info.last_float_reg_write;
        current_float_stack_top = info.float_stack_top;

        switch (word) {
            case "mov": // mov reg, reg/const/addr
                {
                    const src = get_parameter_read_value(paramvals[1]);
                    store_temporary_register_to_reg(src, paramvals[0].value, last_reg_write[0]);
                }
                break;
            case "add":  // add  reg, reg, reg/const
            case "sub":  // sub  reg, reg/const, reg/const
            case "shl":  // shl  reg, reg, reg/const
            case "lshr": // lshr reg, reg, reg/const
            case "ashr": // ashr reg, reg, reg/const
            case "and":  // and  reg, reg, reg/const
            case "or":   // or   reg, reg, reg/const
            case "xor":  // xor  reg, reg, reg/const
            case "mul":  // mul  reg, reg, reg/const
                {
                    const src1 = get_parameter_read_value(paramvals[1]);
                    const src2 = get_parameter_read_value(paramvals[2]);
                    const dst = get_new_temporary_register();

                    add_output_line(dst + " = " + word + " i32 " + src1 + ", " + src2);

                    store_temporary_register_to_reg(dst, paramvals[0].value, last_reg_write[0]);
                }
                break;
            case "load": // load reg, reg/addr, const
                {
                    const src = get_parameter_read_addr(paramvals[1], "i32");
                    const dst = get_new_temporary_register();

                    add_output_line(dst + " = load " + get_load_type("i32") + " " + src + ", align " + paramvals[2].value);

                    store_temporary_register_to_reg(dst, paramvals[0].value, last_reg_write[0]);
                }
                break;
            case "load8s": // load8s reg, reg/addr, const
            case "load8z": // load8z reg, reg/addr, const
            case "load16s": // load16s reg, reg/addr, const
            case "load16z": // load16z reg, reg/addr, const
                {
                    const srctype = (word === "load8s" || word === "load8z") ? "i8" : "i16";
                    const extinstr = (word === "load8s" || word === "load16s") ? "sext" : "zext";

                    const src = get_parameter_read_addr(paramvals[1], srctype);
                    const tmpdst = get_new_temporary_register();
                    const dst = get_new_temporary_register();

                    add_output_line(tmpdst + " = load " + get_load_type(srctype) + " " + src + ", align " + paramvals[2].value);
                    add_output_line(dst + " = " + extinstr + " " + srctype + " " + tmpdst + " to i32");

                    store_temporary_register_to_reg(dst, paramvals[0].value, last_reg_write[0]);
                }
                break;
            case "store": // store reg/const/addr, reg/addr, const
                {
                    const src = get_parameter_read_value(paramvals[0]);
                    const dst = get_parameter_read_addr(paramvals[1], "i32");

                    add_output_line("store i32 " + src + ", i32* " + dst + ", align " + paramvals[2].value);
                }
                break;
            case "store8":  // store8 reg/const, reg/addr, const
            case "store16": // store16 reg/const, reg/addr, const
                {
                    const srctype = (word === "store8") ? "i8" : "i16";

                    const src = get_parameter_read_value(paramvals[0]);
                    const dst = get_parameter_read_addr(paramvals[1], srctype);
                    const src2 = get_new_temporary_register();

                    add_output_line(src2 + " = trunc i32 " + src + " to " + srctype);
                    add_output_line("store " + srctype + " " + src2 + ", " + srctype + "* " + dst + ", align " + paramvals[2].value);
                }
                break;
            case "ext8s":  // ext8s reg, reg
            case "ext16s": // ext16s reg, reg
                {
                    const src = get_parameter_read_value(paramvals[1]);
                    const src2 = get_new_temporary_register();
                    const dst = get_new_temporary_register();

                    const srctype = (word === "ext8s") ? "i8" : "i16";

                    add_output_line(src2 + " = trunc i32 " + src + " to " + srctype);
                    add_output_line(dst + " = sext " + srctype + " " + src2 + " to i32");

                    store_temporary_register_to_reg(dst, paramvals[0].value, last_reg_write[0]);
                }
                break;
            case "ins16": // ins16 reg, reg, reg
            case "ins8ll": // ins8ll reg, reg, reg
                {
                    const src1 = get_parameter_read_value(paramvals[1]);
                    const src2 = get_parameter_read_value(paramvals[2]);
                    const src21 = get_new_temporary_register();
                    const src22 = get_new_temporary_register();
                    const src11 = get_new_temporary_register();
                    const dst = get_new_temporary_register();

                    const srctype = (word === "ins16") ? "i16" : "i8";
                    const andvalue = (word === "ins16") ? 0xffff0000 : 0xffffff00;

                    add_output_line(src21 + " = trunc i32 " + src2 + " to " + srctype);
                    add_output_line(src22 + " = zext " + srctype + " " + src21 + " to i32");
                    add_output_line(src11 + " = and i32 " + src1 + ", " + String(andvalue));
                    add_output_line(dst + " = or i32 " + src11 + ", " + src22);

                    store_temporary_register_to_reg(dst, paramvals[0].value, last_reg_write[0]);
                }
                break;
            case "ins8lh": // ins8lh reg, reg, reg
            case "ins8hl": // ins8hl reg, reg, reg
                {
                    const src1 = get_parameter_read_value(paramvals[1]);
                    const src2 = get_parameter_read_value(paramvals[2]);
                    const src21 = get_new_temporary_register();
                    const src22 = get_new_temporary_register();
                    const src23 = get_new_temporary_register();
                    const src11 = get_new_temporary_register();
                    const dst = get_new_temporary_register();

                    if (word === "ins8lh") {
                        add_output_line(src21 + " = lshr i32 " + src2 + ", 8");
                        add_output_line(src22 + " = trunc i32 " + src21 + " to i8");
                        add_output_line(src23 + " = zext i8 " + src22 + " to i32");
                        add_output_line(src11 + " = and i32 " + src1 + ", " + String(0xffffff00));
                    } else {
                        add_output_line(src21 + " = trunc i32 " + src2 + " to i8");
                        add_output_line(src22 + " = zext i8 " + src21 + " to i32");
                        add_output_line(src23 + " = shl i32 " + src22 + ", 8");
                        add_output_line(src11 + " = and i32 " + src1 + ", " + String(0xffff00ff));
                    }

                    add_output_line(dst + " = or i32 " + src11 + ", " + src23);

                    store_temporary_register_to_reg(dst, paramvals[0].value, last_reg_write[0]);
                }
                break;
            case "ins8hh": // ins8hh reg, reg, reg
                {
                    const src1 = get_parameter_read_value(paramvals[1]);
                    const src2 = get_parameter_read_value(paramvals[2]);
                    const src21 = get_new_temporary_register();
                    const src11 = get_new_temporary_register();
                    const dst = get_new_temporary_register();

                    add_output_line(src21 + " = and i32 " + src2 + ", " + String(0xff00));
                    add_output_line(src11 + " = and i32 " + src1 + ", " + String(0xffff00ff));
                    add_output_line(dst + " = or i32 " + src11 + ", " + src21);

                    store_temporary_register_to_reg(dst, paramvals[0].value, last_reg_write[0]);
                }
                break;
            case "tcall": // tcall reg/addr
                {
                    if (procedure_optimization_level >= 1) {
                        writeback_registers();
                        writeback_float_registers(current_float_stack_top);
                    }

                    if (no_tail_calls) {
                        const addr = get_parameter_read_value(paramvals[0], true);
                        add_output_line("ret i8* " + addr);
                    } else {
                        if (paramvals[0].type === "procaddr") {
                            add_output_line("musttail call fastcc void @" + paramvals[0].value + "(%_cpu* %cpu) nounwind");
                        } else {
                            const dst = get_parameter_read_value(paramvals[0]);
                            const addr = get_int32_to_ptr(dst, "void(%_cpu*)");

                            add_output_line("musttail call fastcc void " + addr + "(%_cpu* %cpu) nounwind");
                        }
                    }
                }
                break;
            case "ctcallz": // ctcallz reg, addr
            case "ctcallnz": // ctcallnz reg, addr
                {
                    if (procedure_optimization_level >= 1) {
                        writeback_registers();
                        writeback_float_registers(current_float_stack_top);
                    }

                    const condreg = get_parameter_read_value(paramvals[0]);
                    const cond = get_new_temporary_register();
                    const labelt = get_new_label();
                    const labelf = get_new_label();

                    const condtype = (word === "ctcallz") ? "eq" : "ne";

                    add_output_line(cond + " = icmp " + condtype + " i32 " + condreg + ", 0");
                    add_output_line("br i1 " + cond + ", label %" + labelt + ", label %" + labelf);
                    add_output_line(labelt + ":");

                    if (no_tail_calls) {
                        const addr = get_parameter_read_value(paramvals[1], true);
                        add_output_line("ret i8* " + addr);
                    } else {
                        add_output_line("musttail call fastcc void @" + paramvals[1].value + "(%_cpu* %cpu) nounwind");

                        add_output_line("ret void");
                    }
                    add_output_line(labelf + ":");
                }
                break;
            case "cmovz": // cmovz reg, reg, reg/const, reg/const
                {
                    const condreg = get_parameter_read_value(paramvals[0]);
                    const src1 = get_parameter_read_value(paramvals[2]);
                    const src2 = get_parameter_read_value(paramvals[3]);
                    const cond = get_new_temporary_register();
                    const dst = get_new_temporary_register();

                    add_output_line(cond + " = icmp eq i32 " + condreg + ", 0");
                    add_output_line(dst + " = select i1 " + cond + ", i32 " + src1 + ", i32 " + src2);

                    store_temporary_register_to_reg(dst, paramvals[1].value, last_reg_write[0]);
                }
                break;
            case "cmoveq":  // cmoveq reg, reg/const, reg, reg/const, reg/const
            case "cmovult": // cmovult reg, reg/const, reg, reg/const, reg/const
            case "cmovugt": // cmovugt reg, reg/const, reg, reg/const, reg/const
            case "cmovslt": // cmovslt reg, reg/const, reg, reg/const, reg/const
            case "cmovsgt": // cmovsgt reg, reg/const, reg, reg/const, reg/const
                {
                    const condreg1 = get_parameter_read_value(paramvals[0]);
                    const condreg2 = get_parameter_read_value(paramvals[1]);
                    const src1 = get_parameter_read_value(paramvals[3]);
                    const src2 = get_parameter_read_value(paramvals[4]);
                    const cond = get_new_temporary_register();
                    const dst = get_new_temporary_register();

                    const condtype = word.substring(4);

                    add_output_line(cond + " = icmp " + condtype + " i32 " + condreg1 + ", " + condreg2);
                    add_output_line(dst + " = select i1 " + cond + ", i32 " + src1 + ", i32 " + src2);

                    store_temporary_register_to_reg(dst, paramvals[2].value, last_reg_write[0]);
                }
                break;
            case "call": // call funcaddr [$/reg/const]
                {
                    const src = new Array(paramvals.length);

                    if (procedure_optimization_level >= 1) {
                        writeback_registers();
                        writeback_float_registers(current_float_stack_top);
                    }

                    const func = func_list.get(current_line.param1);

                    for (let i = 0; i < paramvals.length; i++) {
                        src[i] = get_parameter_read_value(paramvals[i], (func.params[i].type === PT_Pointer), true);
                    }

                    let srcstr = "";
                    for (let i = 0; i < src.length; i++) {
                        let datatype;
                        switch (func.params[i].type) {
                            case PT_Cpu:
                                datatype = "%_cpu*";
                                break;
                            case PT_Pointer:
                                datatype = "i8*";
                                break;
                            default:
                                datatype = "i32";
                                break;
                        }

                        if (i > 0) {
                            srcstr += ", ";
                        }
                        srcstr = srcstr + datatype + " " + src[i];
                    }

                    if (procedure_optimization_level >= 1) {
                        for (let i = 0; i < num_regs; i++) {
                            register_state[i] = RS_Empty;
                        }
                        // todo: vycistit vsetko, alebo iba x86 registre ?
                        current_temporary_register = new Map(); // clear list

                        for (let i = 0; i < num_float_regs; i++) {
                            float_reg_state[i] = RS_Empty;
                        }
                        current_temporary_float_register = new Map(); // clear list

                        for (let i = 0; i < num_regs64; i++) {
                            register64_state[i] = RS_Empty;
                        }
                        current_temporary_register64 = new Map(); // clear list
                    }

                    if (func.has_return_value) {
                        const dst = get_new_temporary_register();

                        add_output_line(dst + " = call " + (func.return_value_is_pointer ? "i8*" : "i32") + " @" + func.real_name + "(" + srcstr + ") nounwind");

                        if (func.return_value_is_pointer) {
                            let dst2;

                            if (pointers_with_offset) {
                                dst2 = get_addr_to_int32(dst, "i8", true);
                            } else {
                                dst2 = get_new_temporary_register();

                                add_output_line(dst2 + " = ptrtoint i8* " + dst + " to i32");
                            }

                            store_temporary_register_to_reg(dst2, "tmp0", last_reg_write[0]);
                        } else {
                            store_temporary_register_to_reg(dst, "tmp0", last_reg_write[0]);
                        }
                    } else {
                        add_output_line("call void @" + func.real_name + "(" + srcstr + ") nounwind");
                    }
                }
                break;
            case "imul": // imul reg, reg, reg, reg/const
            case "umul": // umul reg, reg, reg, reg/const
                {
                    const src1 = get_parameter_read_value(paramvals[2]);
                    const src2 = get_parameter_read_value(paramvals[3]);
                    const src11 = get_new_temporary_register();
                    const src21 = get_new_temporary_register();
                    const dst = get_new_temporary_register();
                    const dstlo = get_new_temporary_register();
                    const tmpdst = get_new_temporary_register();
                    const dsthi = get_new_temporary_register();

                    const extinstr = (word === "imul") ? "sext" : "zext";

                    add_output_line(src11 + " = " + extinstr + " i32 " + src1 + " to i64");
                    add_output_line(src21 + " = " + extinstr + " i32 " + src2 + " to i64");
                    add_output_line(dst + " = mul i64 " + src11 + ", " + src21);
                    add_output_line(dstlo + " = trunc i64 " + dst + " to i32");
                    add_output_line(tmpdst + " = lshr i64 " + dst + ", 32");
                    add_output_line(dsthi + " = trunc i64 " + tmpdst + " to i32");

                    store_temporary_register_to_reg(dstlo, paramvals[0].value, last_reg_write[0]);
                    store_temporary_register_to_reg(dsthi, paramvals[1].value, last_reg_write[1]);
                }
                break;
            case "ifz":  // ifz reg
            case "ifnz": // ifnz reg
                {
                    if (procedure_optimization_level >= 1) {
                        if (info.if_contains_call) {
                            writeback_registers();
                        }
                        if (info.if_contains_call || info.if_changes_st_top) {
                            writeback_float_registers(current_float_stack_top);
                        }
                    }

                    const condreg = get_parameter_read_value(paramvals[0]);
                    const cond = get_new_temporary_register();
                    const labelt = get_new_label();
                    const labelf = get_new_label();

                    const condtype = (word === "ifz") ? "eq" : "ne";

                    if (procedure_optimization_level >= 1) {
                        if_reg_state = register_state.slice();
                        if_float_reg_state = float_reg_state.slice();
                        if_reg64_state = register64_state.slice();
                    }

                    add_output_line(cond + " = icmp " + condtype + " i32 " + condreg + ", 0");
                    add_output_line("br i1 " + cond + ", label %" + labelt + ", label %" + labelf);
                    add_output_line(labelt + ":");

                    endif_label = labelf;
                }
                break;
            case "endif":
                {
                    if (procedure_optimization_level >= 1) {
                        for (let i = 0; i < num_regs; i++) {
                            if (register_state[i] === if_reg_state[i]) continue;

                            if (register_state[i] === RS_Write) {
                                writeback_register(i);
                            }

                            if (if_reg_state[i] === RS_Write) {
                                if (register_state[i] === RS_Empty) {
                                    get_parameter_read_value(param_struct("reg", registers_base_list[i]));
                                }
                                register_state[i] = RS_Write;
                            }
                        }

                        if (info.if_contains_call || info.if_changes_st_top) {
                            writeback_float_registers(current_float_stack_top);

                            for (let i = 0; i < num_float_regs; i++) {
                                float_reg_state[i] = RS_Empty;
                            }
                            current_temporary_float_register = new Map(); // clear list
                        } else {
                            let top = "";

                            for (let i = 0; i < num_float_regs; i++) {
                                if (float_reg_state[i] === if_float_reg_state[i]) continue;

                                if (float_reg_state[i] === RS_Write) {
                                    if (top === "") {
                                        top = get_parameter_read_value(param_struct("reg", "st_top"));
                                    }
                                    writeback_float_register(i, top, current_float_stack_top);
                                }

                                if (float_reg_state[i] !== if_float_reg_state[i]) {
                                    float_reg_state[i] = RS_Empty;
                                }
                            }
                        }

                        for (let i = 0; i < num_regs; i++) {
                            if (register_state[i] !== if_reg_state[i]) {
                                register_state[i] = RS_Empty;
                            }
                        }

                        for (let i = 0; i < num_regs64; i++) {
                            if (register64_state[i] !== if_reg64_state[i]) {
                                register64_state[i] = RS_Empty;
                            }
                        }
                    }

                    add_output_line("br label %" + endif_label);
                    add_output_line(endif_label + ":");
                }
                break;
            case "ctlz": // ctlz reg, reg
                {
                    const src = get_parameter_read_value(paramvals[1]);
                    const dst = get_new_temporary_register();

                    add_output_line(dst + " = call i32 @llvm.ctlz.i32(i32 " + src + ", i1 0)");

                    store_temporary_register_to_reg(dst, paramvals[0].value, last_reg_write[0]);
                }
                break;
            case "bswap": // bswap reg, reg
                {
                    const src = get_parameter_read_value(paramvals[1]);
                    const dst = get_new_temporary_register();

                    add_output_line(dst + " = call i32 @llvm.bswap.i32(i32 " + src + ")");

                    store_temporary_register_to_reg(dst, paramvals[0].value, last_reg_write[0]);
                }
                break;
            case "DIV_64_ZE": // DIV_64_ZE reg/const
            case "IDIV_64_SE": // IDIV_64_SE reg/const
                {
                    const src1 = get_parameter_read_value(param_struct("reg", "eax"));
                    const src2 = get_parameter_read_value(paramvals[0]);
                    const dst1 = get_new_temporary_register();
                    const dst2 = get_new_temporary_register();

                    const prefix = (word === "DIV_64_ZE") ? "u" : "s";

                    add_output_line(dst1 + " = " + prefix + "div i32 " + src1 + ", " + src2);
                    add_output_line(dst2 + " = " + prefix + "rem i32 " + src1 + ", " + src2);

                    store_temporary_register_to_reg(dst1, "eax", last_reg_write[0]);
                    store_temporary_register_to_reg(dst2, "edx", last_reg_write[1]);
                }
                break;
            case "FLDCW_UINT16": // FLDCW_UINT16 reg/const
                {
                    const src = get_parameter_read_value(paramvals[0]);
                    const dst = get_new_temporary_register();

                    add_output_line(dst + " = and i32 " + src + ", " + String(0xffff));

                    store_temporary_register_to_reg(dst, "st_cw", last_reg_write[0]);
                }
                break;
            case "FNSTCW_VOID":
                {
                    const src = get_parameter_read_value(param_struct("reg", "st_cw"));

                    store_temporary_register_to_reg(src, "tmp0", last_reg_write[0]);
                }
                break;
            case "FNSTSW_VOID":
                {
                    const src1 = get_parameter_read_value(param_struct("reg", "st_top"));
                    const src2 = get_parameter_read_value(param_struct("reg", "st_sw_cond"));
                    const dst1 = get_new_temporary_register();
                    const dst2 = get_new_temporary_register();

                    add_output_line(dst1 + " = shl i32 " + src1 + ", 11");
                    add_output_line(dst2 + " = add i32 " + src2 + ", " + dst1);

                    store_temporary_register_to_reg(dst2, "tmp0", last_reg_write[0]);
                }
                break;
            case "FCHS_VOID":
                {
                    const top = get_parameter_read_value(param_struct("reg", "st_top"));
                    const src = get_float_reg_value(top, 0, current_float_stack_top);
                    const dst = get_new_temporary_register();

                    add_output_line(dst + " = fneg double " + src);

                    store_temporary_register_to_float_reg(dst, top, 0, current_float_stack_top, last_float_reg_write[0]);
                    store_temporary_register_to_reg("0", "st_sw_cond", last_reg_write[0]);
                }
                break;
            case "FXCH_ST": // FXCH_ST const
                {
                    const top = get_parameter_read_value(param_struct("reg", "st_top"));
                    const index = paramvals[0].ivalue;
                    const src1 = get_float_reg_value(top, 0, current_float_stack_top);
                    const src2 = get_float_reg_value(top, index, current_float_stack_top);

                    store_temporary_register_to_float_reg(src1, top, index, current_float_stack_top, last_float_reg_write[1]);
                    store_temporary_register_to_float_reg(src2, top, 0, current_float_stack_top, last_float_reg_write[0]);
                    store_temporary_register_to_reg("0", "st_sw_cond", last_reg_write[0]);
                }
                break;
            case "FILD_INT32": // FILD_INT32 reg/const
            case "FLD_FLOAT": // FLD_FLOAT reg/const
            case "FLD_ST": // FLD_ST const
            case "FLD1_VOID":
            case "FLDLG2_VOID":
            case "FLDLN2_VOID":
            case "FLDZ_VOID":
                {
                    const top1 = get_parameter_read_value(param_struct("reg", "st_top"));

                    let src, dst;
                    switch (word) {
                        case "FILD_INT32": // FILD_INT32 reg/const
                            src = get_parameter_read_value(paramvals[0]);
                            dst = get_new_temporary_register();
                            add_output_line(dst + " = sitofp i32 " + src + " to double");
                            break;
                        case "FLD_FLOAT": { // FLD_FLOAT reg/const
                            src = get_parameter_read_value(paramvals[0]);
                            const tmp1 = get_new_temporary_register();
                            dst = get_new_temporary_register();
                            add_output_line(tmp1 + " = bitcast i32 " + src + " to float");
                            add_output_line(dst + " = fpext float " + tmp1 + " to double");
                            break;
                        }
                        case "FLD_ST": { // FLD_ST const
                            const index = paramvals[0].ivalue;
                            dst = get_float_reg_value(top1, index, current_float_stack_top);
                            break;
                        }
                        case "FLD1_VOID":
                            dst = "1.0";
                            break;
                        case "FLDLG2_VOID":
                            dst = "0.30102999566398119521";
                            break;
                        case "FLDLN2_VOID":
                            dst = "0.69314718055994530942";
                            break;
                        case "FLDZ_VOID":
                            dst = "0.0";
                            break;
                        default:
                            throw new DException("core.exception.AssertError");
                    }

                    const tmp2 = get_new_temporary_register();
                    const top2 = get_new_temporary_register();

                    add_output_line(tmp2 + " = add i32 " + top1 + ", 7");
                    add_output_line(top2 + " = and i32 " + tmp2 + ", 7");

                    store_temporary_register_to_float_reg(dst, top2, 0, (current_float_stack_top + 7) & 7, last_float_reg_write[0]);
                    store_temporary_register_to_reg(top2, "st_top", last_reg_write[1]);
                    store_temporary_register_to_reg("0", "st_sw_cond", last_reg_write[0]);
                }
                break;
            case "FST_FLOAT":
            case "FST_ST": // FST_ST const
            case "FSTP_FLOAT":
            case "FSTP_ST": // FSTP_ST const
                {
                    const top = get_parameter_read_value(param_struct("reg", "st_top"));

                    if (word === "FST_ST" || word === "FSTP_ST") {
                        const index = paramvals[0].ivalue;
                        if (index !== 0) {
                            const src = get_float_reg_value(top, 0, current_float_stack_top);
                            store_temporary_register_to_float_reg(src, top, index, current_float_stack_top, last_float_reg_write[0]);
                        }
                    } else {
                        const src = get_float_reg_value(top, 0, current_float_stack_top);
                        const tmp = get_new_temporary_register();
                        const dst = get_new_temporary_register();

                        add_output_line(tmp + " = fptrunc double " + src + " to float");
                        add_output_line(dst + " = bitcast float " + tmp + " to i32");
                        store_temporary_register_to_reg(dst, "tmp0", last_reg_write[2]);
                    }

                    if (word === "FSTP_FLOAT" || word === "FSTP_ST") {
                        increase_float_stack_top(top, 1, last_reg_write[1], current_float_stack_top);
                    }

                    store_temporary_register_to_reg("0", "st_sw_cond", last_reg_write[0]);
                }
                break;
            case "FIADD_INT32": // FIADD_INT32 reg/const
                binary_float_instr("fadd", 1, false, false, false, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FADD_FLOAT": // FADD_FLOAT reg/const
                binary_float_instr("fadd", 2, false, false, false, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FADD_ST": // FADD_ST const
                binary_float_instr("fadd", 0, false, false, false, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FADD_TO_ST": // FADD_TO_ST const
                binary_float_instr("fadd", 0, true, true, false, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FADDP_ST": // FADDP_ST const
                binary_float_instr("fadd", 0, true, true, true, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FISUB_INT32": // FISUB_INT32 reg/const
                binary_float_instr("fsub", 1, false, false, false, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FISUBR_INT32": // FISUBR_INT32 reg/const
                binary_float_instr("fsub", 1, true, false, false, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FSUB_FLOAT": // FSUB_FLOAT reg/const
                binary_float_instr("fsub", 2, false, false, false, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FSUB_ST": // FSUB_ST const
                binary_float_instr("fsub", 0, false, false, false, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FSUB_TO_ST": // FSUB_TO_ST const
                binary_float_instr("fsub", 0, true, true, false, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FSUBP_ST": // FSUBP_ST const
                binary_float_instr("fsub", 0, true, true, true, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FSUBR_FLOAT": // FSUBR_FLOAT reg/const
                binary_float_instr("fsub", 2, true, false, false, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FSUBR_ST": // FSUBR_ST const
                binary_float_instr("fsub", 0, true, false, false, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FSUBRP_ST": // FSUBRP_ST const
                binary_float_instr("fsub", 0, false, true, true, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FIMUL_INT32": // FIMUL_INT32 reg/const
                binary_float_instr("fmul", 1, false, false, false, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FMUL_FLOAT": // FMUL_FLOAT reg/const
                binary_float_instr("fmul", 2, false, false, false, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FMUL_ST": // FMUL_ST const
                binary_float_instr("fmul", 0, false, false, false, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FMUL_TO_ST": // FMUL_TO_ST const
                binary_float_instr("fmul", 0, true, true, false, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FMULP_ST": // FMULP_ST const
                binary_float_instr("fmul", 0, true, true, true, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FDIV_FLOAT": // FDIV_FLOAT reg/const
                binary_float_instr("fdiv", 2, false, false, false, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FDIV_ST": // FDIV_ST const
                binary_float_instr("fdiv", 0, false, false, false, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FDIV_TO_ST": // FDIV_TO_ST const
                binary_float_instr("fdiv", 0, true, true, false, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FDIVP_ST": // FDIVP_ST const
                binary_float_instr("fdiv", 0, true, true, true, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FDIVR_FLOAT": // FDIVR_FLOAT reg/const
                binary_float_instr("fdiv", 2, true, false, false, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FDIVR_ST": // FDIVR_ST const
                binary_float_instr("fdiv", 0, true, false, false, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FDIVRP_ST": // FDIVRP_ST const
                binary_float_instr("fdiv", 0, false, true, true, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FIDIV_INT32": // FIDIV_INT32 reg/const
                binary_float_instr("fdiv", 1, false, false, false, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FIDIVR_INT32": // FIDIVR_INT32 reg/const
                binary_float_instr("fdiv", 1, true, false, false, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FCOM_FLOAT": // FCOM_FLOAT reg/const
                compare_float_instr(2, 0, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top);
                break;
            case "FCOM_ST": // FCOM_ST const
            case "FUCOM_ST": // FUCOM_ST const
                compare_float_instr(0, 0, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top);
                break;
            case "FCOMP_FLOAT": // FCOMP_FLOAT reg/const
                compare_float_instr(2, 1, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top);
                break;
            case "FCOMP_ST": // FCOMP_ST const
            case "FUCOMP_ST": // FUCOMP_ST const
                compare_float_instr(0, 1, paramvals[0], last_reg_write[0], last_reg_write[1], current_float_stack_top);
                break;
            case "FCOMPP_VOID":
            case "FUCOMPP_VOID":
                compare_float_instr(0, 2, param_struct("const", "1", 1), last_reg_write[0], last_reg_write[1], current_float_stack_top);
                break;
            case "FMOD_VOID":
                binary_float_instr("frem", 0, false, true, true, param_struct("const", "1", 1), last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FMODR_VOID":
                binary_float_instr("frem", 0, true, true, true, param_struct("const", "1", 1), last_reg_write[0], last_reg_write[1], current_float_stack_top, last_float_reg_write[0]);
                break;
            case "FSQRT_VOID":
            case "FSIN_VOID":
            case "FCOS_VOID":
            case "FLOG_VOID":
            case "FLOG10_VOID":
            case "FABS_VOID":
            case "FROUND_VOID":
                {
                    const top = get_parameter_read_value(param_struct("reg", "st_top"));
                    const src = get_float_reg_value(top, 0, current_float_stack_top);
                    const dst = get_new_temporary_register();

                    let instr;
                    switch (word) {
                        case "FSQRT_VOID":
                            instr = "sqrt";
                            break;
                        case "FSIN_VOID":
                            instr = "sin";
                            break;
                        case "FCOS_VOID":
                            instr = "cos";
                            break;
                        case "FLOG_VOID":
                            instr = "log";
                            break;
                        case "FLOG10_VOID":
                            instr = "log10";
                            break;
                        case "FABS_VOID":
                            instr = "fabs";
                            break;
                        case "FROUND_VOID":
                            instr = "round";
                            break;
                        default:
                            throw new DException("core.exception.AssertError");
                    }

                    add_output_line(dst + " = call double @llvm." + instr + ".f64(double " + src + ")");

                    store_temporary_register_to_float_reg(dst, top, 0, current_float_stack_top, last_float_reg_write[0]);
                    store_temporary_register_to_reg("0", "st_sw_cond", last_reg_write[0]);
                }
                break;
            case "FTAN_VOID":
                {
                    const top1 = get_parameter_read_value(param_struct("reg", "st_top"));
                    const src = get_float_reg_value(top1, 0, current_float_stack_top);
                    const dst = get_new_temporary_register();

                    add_output_line(dst + " = call double @llvm.tan.f64(double " + src + ")");

                    store_temporary_register_to_float_reg(dst, top1, 0, current_float_stack_top, last_float_reg_write[0]);

                    const tmp2 = get_new_temporary_register();
                    const top2 = get_new_temporary_register();

                    add_output_line(tmp2 + " = add i32 " + top1 + ", 7");
                    add_output_line(top2 + " = and i32 " + tmp2 + ", 7");

                    store_temporary_register_to_float_reg("1.0", top2, 0, (current_float_stack_top + 7) & 7, last_float_reg_write[1]);
                    store_temporary_register_to_reg(top2, "st_top", last_reg_write[1]);
                    store_temporary_register_to_reg("0", "st_sw_cond", last_reg_write[0]);
                }
                break;
            case "FPOW_VOID":
            case "FPOWR_VOID":
                {
                    const top = get_parameter_read_value(param_struct("reg", "st_top"));
                    const src1 = get_float_reg_value(top, 0, current_float_stack_top);
                    const src2 = get_float_reg_value(top, 1, current_float_stack_top);
                    const dst = get_new_temporary_register();

                    const reverse_params = (word === "FPOWR_VOID") ? true : false;
                    add_output_line(dst + " = call double @llvm.pow.f64(double " + (reverse_params ? src2 : src1) + ", double " + (reverse_params ? src1 : src2) + ")");

                    store_temporary_register_to_float_reg(dst, top, 1, current_float_stack_top, last_float_reg_write[0]);
                    increase_float_stack_top(top, 1, last_reg_write[1], current_float_stack_top);
                    store_temporary_register_to_reg("0", "st_sw_cond", last_reg_write[0]);
                }
                break;
            case "FYL2X_VOID":
                {
                    const top = get_parameter_read_value(param_struct("reg", "st_top"));
                    const src1 = get_float_reg_value(top, 0, current_float_stack_top);
                    const tmp = get_new_temporary_register();

                    add_output_line(tmp + " = call double @llvm.log2.f64(double " + src1 + ")");

                    const src2 = get_float_reg_value(top, 1, current_float_stack_top);
                    const dst = get_new_temporary_register();

                    add_output_line(dst + " = fmul double " + src2 + ", " + tmp);

                    store_temporary_register_to_float_reg(dst, top, 1, current_float_stack_top, last_float_reg_write[0]);
                    increase_float_stack_top(top, 1, last_reg_write[1], current_float_stack_top);
                    store_temporary_register_to_reg("0", "st_sw_cond", last_reg_write[0]);
                }
                break;
            default:
                write_error2("Unhandled instruction: " + current_line.orig);
                return false;
        }
    }

    if (!no_tail_calls) {
        add_output_line("ret void");
    }
    return true;
}

function write_all_sync(fd, buf) {
    let pos = 0;
    while (pos < buf.length) {
        try {
            pos += fs.writeSync(fd, buf, pos, buf.length - pos);
        } catch (e) {
            if (e.code !== 'EAGAIN') throw e;
        }
    }
}

function write_output() {
    flush_output_lines();

    if (output_filename === "") {
        for (const chunk of output_chunks) {
            write_all_sync(1, chunk);
        }
    } else {
        const fd = fs.openSync(output_filename, "w");

        for (const chunk of output_chunks) {
            write_all_sync(fd, chunk);
        }

        fs.closeSync(fd);
    }
}

function write_usage() {
    stderr_writeln("Usage: llasm [OPTIONS] INPUT_FILE");
    stderr_writeln("  -o OUTPUT_FILE  write output to a file instead of to stdout");
    stderr_writeln("  -I PATH         add directory to search path for includes");
    stderr_writeln("  -O              set optimization level 2");
    stderr_writeln("  -O2             set optimization level 2");
    stderr_writeln("  -O1             set optimization level 1");
    stderr_writeln("  -p              output preprocessed file");
    stderr_writeln("  -pic            generate position independent code");
    stderr_writeln("  -m64            set generated pointer size to 64 bits");
    stderr_writeln("  -ptrofs         use pointers with offset (requires -m64)");
    stderr_writeln("  -no-tail-calls  disable generating tail calls");
    stderr_writeln("  -inline-idiv    allow inlining integer division instructions");
    stderr_writeln("  -inline-float   allow inlining floating point instructions");
    stderr_writeln("  -inline-float2  allow inlining floating point intrinsics/functions");
    stderr_writeln("  -func-name A=B  rename function name A to B");
}

// helpers for ddata_struct.data (ubyte[] with explicit capacity handling)
function new_ddata() {
    return { isaddr: false, data: new Uint8Array(0), datalen: 0, addr: "" };
}

function ddata_extend(d, numbytes) {
    if (d.datalen + numbytes - 1 >= d.data.length) {
        const newdata = new Uint8Array(numbytes + 1 + 2 * d.data.length);
        newdata.set(d.data);
        d.data = newdata;
    }
}

function ddata_trim(d) {
    if (d.data.length !== d.datalen) {
        d.data = d.data.slice(0, d.datalen);
    }
}

const hex_escape = [];
for (let i = 0; i < 256; i++) {
    hex_escape.push("\\" + "0123456789ABCDEF"[(i >> 4) & 0x0f] + "0123456789ABCDEF"[i & 0x0f]);
}

function data_to_string(data, datalen) {
    const parts = [];
    for (let pos = 0; pos < datalen; pos += 4096) {
        const end = Math.min(datalen, pos + 4096);
        let str = "";
        for (let i = pos; i < end; i++) {
            str += hex_escape[data[i]];
        }
        parts.push(str);
    }
    return parts.join("");
}

function sorted_keys(list) {
    // D: list.keys.sort() - strings are compared by code units
    return Array.from(list.keys()).sort();
}

// not in the original: body of a procedure that could not be converted (--keep-going)
function add_trap_body() {
    add_output_line("call void @llvm.trap()");
    add_output_line("unreachable");
}

function main(args) {
    input_filename = "";
    output_filename = "";
    return_procedure = "";
    dispatcher_procedure = "";
    include_directories = [];
    output_preprocessed_file = false;
    global_optimization_level = 0;
    position_independent_code = false;
    old_bitcode = false;
    no_tail_calls = false;
    pointer_size_64 = false;
    pointers_with_offset = false;
    inline_idiv_instr = false;
    inline_float_instr = false;
    inline_float2_instr = false;
    function_names = new Map();
    for (let i = 1; i < args.length; i++) {
        switch (args[i]) {
            case "-o":
                if (i + 1 === args.length) {
                    stderr_writeln("Missing argument: " + args[i]);
                    write_usage();
                    return 2;
                }

                output_filename = args[i + 1];
                i++;
                break;
            case "-I":
                if (i + 1 === args.length) {
                    stderr_writeln("Missing argument: " + args[i]);
                    write_usage();
                    return 2;
                }

                include_directories.push(args[i + 1]);
                i++;
                break;
            case "-O":
            case "-O2":
                global_optimization_level = 2;
                break;
            case "-O1":
                global_optimization_level = 1;
                break;
            case "-no-tail-calls":
                no_tail_calls = true;
                break;
            case "-p":
                output_preprocessed_file = true;
                break;
            case "-pic":
                position_independent_code = true;
                break;
            case "-m64":
                pointer_size_64 = true;
                break;
            case "-ptrofs":
                pointers_with_offset = true;
                break;
            case "-inline-idiv":
                inline_idiv_instr = true;
                break;
            case "-inline-float":
                inline_float_instr = true;
                break;
            case "-inline-float2":
                inline_float2_instr = true;
                break;
            case "--keep-going": // not in the original
                keep_going = true;
                break;
            case "-func-name":
                if (i + 1 === args.length) {
                    stderr_writeln("Missing argument: " + args[i]);
                    write_usage();
                    return 2;
                }

                {
                    const fname = str_split_strip(args[i + 1], '=');
                    if (fname.length !== 2 || fname[0] === "" || fname[1] === "" || function_names.has(fname[0])) {
                        stderr_writeln("Bad argument: " + args[i] + " " + args[i + 1]);
                        write_usage();
                        return 2;
                    }

                    function_names.set(fname[0], fname[1]);
                    i++;
                }
                break;
            default:
                if (input_filename === "") {
                    input_filename = args[i];
                } else {
                    stderr_writeln("Bad argument: " + args[i]);
                    write_usage();
                    return 1;
                }
        }
    }

    if (pointers_with_offset && !pointer_size_64) {
        stderr_writeln("Parameter -ptrofs requires also parameter -m64");
        write_usage();
        return 3;
    }

    if (input_filename === "") {
        stderr_writeln("Missing input filename");
        write_usage();
        return 3;
    }

    if (!exists(input_filename)) {
        stderr_writeln("Input file not found: " + input_filename);
        write_usage();
        return 4;
    }

    initialize();

    input_directory = path.dirname(absolutePath(input_filename));

    file_input_level = 0;
    file_input_stack = [{
        ismacro: false,
        name: input_filename,
        fullpath: absolutePath(input_filename),
        linenum: 0,
        fd: open_input_file(input_filename),
        params: []
    }];

    end_of_input = false;
    input_reading_proc = false;
    input_reading_dataseg = false;
    local_proc_names = [];

    num_output_lines = 0;

    let current_proc_failed = false; // --keep-going

    while (true) {
        read_next_line();
        if (end_of_input) break;

        // preprocessing
        if (current_line.word === "include") {
            if (output_preprocessed_file) {
                add_output_line(";" + current_line.orig);
            }

            if (current_line.params === "") {
                write_error("Missing include filename");
                return 5;
            }

            if (!add_include_to_stack(current_line.params)) {
                return 6;
            }

            continue;
        }

        if (current_line.word === "macro") {
            if (output_preprocessed_file) {
                add_output_line(";" + current_line.orig);
            }

            if (current_line.param1 === "") {
                write_error("Missing macro name");
                return 7;
            }

            if (macro_list.has(current_line.param1)) {
                write_error("Macro already defined: " + current_line.param1);
                return 8;
            }

            if (keywords_list.has(current_line.param1) || (instructions_list.has(current_line.param1) && !instructions_list.get(current_line.param1).inlined_instr)) {
                write_error("Macro name equals keyword/instruction: " + current_line.param1);
                return 9;
            }

            const newmacro = { name: current_line.param1, params: get_current_params2(), index: [], lines: [] };

            const index_sort = [];
            for (let i = 0; i < newmacro.params.length; i++) {
                index_sort.push([i, newmacro.params[i].length]);
            }

            // sort!(paramsComp): longer parameter names first
            // (Array.prototype.sort is stable, D's sort is not - the order of
            // names with equal length can differ, see notes in the report)
            index_sort.sort(function (x, y) { return y[1] - x[1]; });

            for (let i = 0; i < index_sort.length; i++) {
                newmacro.index.push(index_sort[i][0]);
            }

            while (true) {
                read_next_line();
                if (end_of_input) {
                    stderr_writeln("Missing end of macro: " + newmacro.name);
                    return 10;
                }

                if (current_line.word === "endm") {
                    if (current_line.params !== "") {
                        write_error("Additional data after macro end: " + newmacro.name);
                        return 11;
                    }

                    break;
                }

                newmacro.lines.push(current_line.orig);
            }

            if ((!instructions_list.has(newmacro.name)) || (newmacro.params.length !== instructions_list.get(newmacro.name).params.length)) {
                macro_list.set(newmacro.name, newmacro);
            }

            continue;
        }

        if (macro_list.has(current_line.word)) {
            if (output_preprocessed_file) {
                add_output_line(";" + current_line.orig);
            }

            if (!add_macro_to_stack(current_line.word, get_current_params())) {
                return 12;
            }

            continue;
        }

        if (output_preprocessed_file) {
            add_output_line(current_line.orig);
            if (output_lines.length >= 65536) flush_output_lines();
            continue;
        }

        if (current_line.word === "") {
            continue;
        }

        // not in the original: with --keep-going a bad line inside a procedure
        // marks the procedure as failed and the rest of its body is skipped
        if (keep_going && input_reading_proc && current_line.word === "proc") {
            // the previous procedure has no endp: close it as failed and
            // handle this line as the start of a new procedure
            write_error("Proc inside proc/dataseg");

            const curproc = proc_list.get(current_proc);
            curproc.lines = proc_instructions.slice(0, current_proc_lines);
            curproc.failed = true;
            current_proc_failed = false;
            input_reading_proc = false;
        } else if (keep_going && input_reading_proc && current_line.word !== "endp") {
            if (current_proc_failed) continue;

            if (!instructions_list.has(current_line.word)) {
                write_error("Unknown word: " + current_line.word);
                current_proc_failed = true;
                continue;
            }

            if (!check_instruction_pass1(current_line)) {
                current_proc_failed = true;
                continue;
            }

            proc_instructions[current_proc_lines] = current_line;
            current_proc_lines++;

            continue;
        }

        // normal processing
        if (current_line.word === "define") {
            if (input_reading_proc || input_reading_dataseg) {
                write_error("Define inside proc/dataseg");
                return 13;
            }

            if (current_line.param1 === "") {
                write_error("Define name missing");
                return 14;
            }

            if (define_list.has(current_line.param1)) {
                write_error("Define already defined: " + current_line.param1);
                return 15;
            }

            if (func_list.has(current_line.param1) || registers_list.has(current_line.param1) || dlabel_list.has(current_line.param1) || dataseg_list.has(current_line.param1)) {
                write_error("Define equals func/register/dlabel/dataseg: " + current_line.param1);
                return 16;
            }

            if (proc_list.has(current_line.param1) || extern_list.has(current_line.param1)) {
                write_error("Define defined after proc/extern: " + current_line.param1);
                return 17;
            }

            if (current_line.param1 === current_line.params) {
                write_error("Define value missing: " + current_line.param1);
                return 18;
            }

            define_list.set(current_line.param1, current_line.params.substring(current_line.param1.length + 1).trim());

            continue;
        }

        if (current_line.word === "extern") {
            if (input_reading_proc || input_reading_dataseg) {
                write_error("Extern inside proc/dataseg");
                return 19;
            }

            if (current_line.param1 === "") {
                write_error("Extern name missing");
                return 20;
            }

            let extern_name;

            if (define_list.has(current_line.param1)) {
                extern_name = define_list.get(current_line.param1);

                if (extern_name.indexOf(' ') !== -1) {
                    write_error("Extern name contains spaces: " + extern_name + " (" + current_line.param1 + ")");
                    return 21;
                }
            } else {
                extern_name = current_line.param1;
            }

            if (extern_list.has(extern_name)) {
                write_error("Extern already defined: " + extern_name + " (" + current_line.param1 + ")");
                return 22;
            }

            if (func_list.has(extern_name) || proc_list.has(extern_name) || dlabel_list.has(extern_name) || dataseg_list.has(extern_name)) {
                write_error("Extern equals func/proc/dlabel/dataseg: " + extern_name + " (" + current_line.param1 + ")");
                return 23;
            }

            if (current_line.param1 !== current_line.params) {
                write_error("Additional data after extern: " + current_line.params);
                return 24;
            }

            extern_list.set(extern_name, true);

            continue;
        }

        if (current_line.word === "func" || current_line.word === "funcp" || current_line.word === "funcv") {
            if (input_reading_proc || input_reading_dataseg) {
                write_error("Func inside proc/dataseg");
                return 25;
            }

            if (current_line.param1 === "") {
                write_error("Func name missing");
                return 26;
            }

            if (func_list.has(current_line.param1)) {
                write_error("Func already defined: " + current_line.param1);
                return 27;
            }

            if (define_list.has(current_line.param1) || extern_list.has(current_line.param1) || proc_list.has(current_line.param1) || dlabel_list.has(current_line.param1) || dataseg_list.has(current_line.param1)) {
                write_error("Func equals define/extern/proc/dlabel/dataseg: " + current_line.param1);
                return 28;
            }

            const newfunc = {
                real_name: function_names.has(current_line.param1) ? function_names.get(current_line.param1) : current_line.param1,
                has_return_value: (current_line.word === "func" || current_line.word === "funcp"),
                return_value_is_pointer: (current_line.word === "funcp"),
                params: get_functions_params(get_current_params2())
            };

            func_list.set(current_line.param1, newfunc);

            continue;
        }

        if (current_line.word === "proc") {
            if (input_reading_proc || input_reading_dataseg) {
                write_error("Proc inside proc/dataseg");
                return 29;
            }

            if (current_line.param1 === "") {
                write_error("Proc name missing");
                return 30;
            }

            let proc_name, alias_name;

            if (define_list.has(current_line.param1)) {
                alias_name = current_line.param1;
                proc_name = define_list.get(current_line.param1);

                if (proc_name.indexOf(' ') !== -1) {
                    write_error("Proc name contains spaces: " + proc_name + " (" + alias_name + ")");
                    return 31;
                }
            } else {
                proc_name = current_line.param1;
                alias_name = "";
            }

            if (proc_list.has(proc_name)) {
                write_error("Proc already defined: " + proc_name + " (" + alias_name + ")");
                return 32;
            }

            if (extern_list.has(proc_name) || func_list.has(proc_name) || dlabel_list.has(proc_name) || dataseg_list.has(proc_name)) {
                write_error("Proc equals extern/func/dlabel/dataseg: " + proc_name + " (" + alias_name + ")");
                return 33;
            }

            const newproc = {
                name: proc_name,
                alias_name: alias_name,
                isexternal: false,
                ispublic: false,
                isglobal: false,
                global_name: "",
                lines: [],
                failed: false // --keep-going
            };

            if (current_line.param1 === current_line.params) {
                input_reading_proc = true;
            } else {
                let str = current_line.params.substring(current_line.param1.length + 1).trim();

                if (str === "external") {
                    newproc.isexternal = true;
                } else if (str === "public") {
                    newproc.ispublic = true;
                    input_reading_proc = true;
                } else {
                    let position = str.indexOf(' ');

                    if (position >= 0 && str.substring(0, position) === "global") {
                        newproc.isglobal = true;
                        input_reading_proc = true;

                        str = str.substring(position + 1).trim();

                        position = str.indexOf(' ');
                        if (position >= 0) {
                            write_error("Global proc name contains spaces: " + str);
                            return 34;
                        } else {
                            newproc.global_name = str;
                        }
                    } else {
                        write_error("Unknown aditional data after proc: " + str);
                        return 35;
                    }
                }
            }

            proc_list.set(proc_name, newproc);

            current_proc = newproc.name;
            current_proc_lines = 0;
            current_proc_failed = false;

            if (!newproc.isexternal) {
                local_proc_names.push(newproc.name);
            }

            continue;
        }

        if (current_line.word === "endp") {
            if (!input_reading_proc) {
                write_error("Endp outside proc");
                return 36;
            }

            if (current_line.params !== "") {
                write_error("Additional data after endp: " + current_line.params);
                return 37;
            }

            input_reading_proc = false;

            const curproc = proc_list.get(current_proc);
            curproc.lines = proc_instructions.slice(0, current_proc_lines);
            curproc.failed = current_proc_failed;
            current_proc_failed = false;

            continue;
        }

        if (instructions_list.has(current_line.word)) {
            if (!input_reading_proc) {
                write_error("Instruction outside proc");
                return 38;
            }

            if (!check_instruction_pass1(current_line)) {
                return 39;
            }

            proc_instructions[current_proc_lines] = current_line;
            current_proc_lines++;

            continue;
        }

        if (current_line.word === "datasegment") {
            if (input_reading_proc || input_reading_dataseg) {
                write_error("Datasegment inside proc/dataseg");
                return 40;
            }

            if (current_line.param1 === "") {
                write_error("Datasegment name missing");
                return 41;
            }

            const dataseg_name = current_line.param1.split(".").join("_");

            if (dataseg_name !== current_line.param1) {
                stderr_writeln("Replacing datasegment name " + current_line.param1 + " with " + dataseg_name);
            }

            if (dataseg_list.has(dataseg_name)) {
                write_error("Datasegment already defined: " + dataseg_name);
                return 42;
            }

            if (proc_list.has(dataseg_name) || extern_list.has(dataseg_name) || func_list.has(dataseg_name) || dlabel_list.has(dataseg_name)) {
                write_error("Datasegment equals proc/extern/func/dlabel: " + dataseg_name);
                return 43;
            }

            const newdataseg = {
                name: dataseg_name,
                isconstant: false,
                isuninitialized: false,
                addr_in_ctor: false,
                labels: [],
                data: []
            };

            current_dataseg = newdataseg.name;
            current_dataseg_offset = 0;
            current_dataseg_numlabels = 0;
            dataseg_labels = [];
            current_dataseg_numdata = 0;
            dataseg_data = [];
            current_dataseg_isuninitialized = false;

            input_reading_dataseg = true;

            if (current_line.param1 !== current_line.params) {
                const str = current_line.params.substring(current_line.param1.length + 1).trim();

                if (str === "constant") {
                    newdataseg.isconstant = true;
                } else if (str === "uninitialized") {
                    newdataseg.isuninitialized = true;
                    current_dataseg_isuninitialized = true;
                } else {
                    write_error("Unknown aditional data after dataseg: " + str);
                    return 44;
                }
            }

            dataseg_list.set(dataseg_name, newdataseg);

            continue;
        }

        if (current_line.word === "dlabel") {
            if (!input_reading_dataseg) {
                write_error("Dlabel outside dataseg");
                return 45;
            }

            if (current_line.param1 === "") {
                write_error("Dlabel name missing");
                return 46;
            }

            if (dlabel_list.has(current_line.param1)) {
                write_error("Dlabel already defined: " + current_line.param1);
                return 47;
            }

            if (proc_list.has(current_line.param1) || extern_list.has(current_line.param1) || func_list.has(current_line.param1) || dataseg_list.has(current_line.param1)) {
                write_error("Dlabel equals proc/extern/func/dataseg: " + current_line.param1);
                return 48;
            }

            const newlabel = {
                name: current_line.param1,
                dataseg_name: current_dataseg,
                offset: current_dataseg_offset,
                isglobal: false
            };

            if (current_line.param1 !== current_line.params) {
                const str = current_line.params.substring(current_line.param1.length + 1).trim();

                if (str === "global") {
                    newlabel.isglobal = true;
                } else {
                    write_error("Unknown aditional data after dlabel: " + str);
                    return 49;
                }
            }

            dataseg_labels[current_dataseg_numlabels] = newlabel;
            current_dataseg_numlabels++;

            dlabel_list.set(current_line.param1, newlabel);

            continue;
        }

        if (current_line.word === "dalign") {
            if (!input_reading_dataseg) {
                write_error("Dalign outside dataseg");
                return 50;
            }

            if (current_line.param1 === "") {
                write_error("Dalign parameter missing");
                return 51;
            }

            if (!is_number(current_line.param1)) {
                write_error("Dalign parameter is not a number: " + current_line.param1);
                return 52;
            }

            if (current_line.param1 !== current_line.params) {
                write_error("Unknown aditional data after dalign: " + current_line.params);
                return 53;
            }

            const alignnum = Number(BigInt.asIntN(32, get_number_value(current_line.param1)));

            if (alignnum !== 1 && alignnum !== 2 && alignnum !== 4) {
                write_error("Dalign has wrong alignment: " + current_line.param1);
                return 54;
            }

            if (alignnum > 1) {
                const alignment = current_dataseg_offset % alignnum;
                if (alignment > 0) {
                    const numbytes = alignnum - alignment;

                    if (current_dataseg_numdata > 0 && !dataseg_data[current_dataseg_numdata - 1].isaddr) {
                        // extend existing data
                        const last = dataseg_data[current_dataseg_numdata - 1];
                        const datalen = last.datalen;

                        ddata_extend(last, numbytes);

                        last.data.fill(0, datalen, datalen + numbytes);

                        last.datalen += numbytes;
                    } else {
                        // add data
                        const d = new_ddata();
                        d.isaddr = false;
                        d.data = new Uint8Array(numbytes);
                        d.datalen = numbytes;
                        d.addr = "";

                        dataseg_data[current_dataseg_numdata] = d;
                        current_dataseg_numdata++;
                    }

                    current_dataseg_offset += numbytes;
                }
            }

            continue;
        }

        if (current_line.word === "db") {
            if (!input_reading_dataseg) {
                write_error("Db outside dataseg");
                return 55;
            }

            if (current_dataseg_isuninitialized) {
                write_error("Db inside uninitialized dataseg");
                return 56;
            }

            if (current_line.param1 === "") {
                write_error("Db parameter missing");
                return 57;
            }

            if (!is_number(current_line.param1)) {
                write_error("Db parameter is not a number: " + current_line.param1);
                return 58;
            }

            let dbdup = 1;

            if (current_line.param1 !== current_line.params) {
                let str = current_line.params.substring(current_line.param1.length + 1).trim();

                const position = str.indexOf(' ');

                if (position >= 0 && str.substring(0, position) === "dup") {
                    str = str.substring(position + 1).trim();

                    if (!is_number(str)) {
                        write_error("Db dup parameter is not a number: " + str);
                        return 59;
                    }

                    dbdup = to_int(get_number_value(str));

                    if (dbdup < 1) {
                        write_error("Db dup parameter is less than 1: " + str);
                        return 60;
                    }
                } else {
                    write_error("Unknown aditional data after db: " + str);
                    return 61;
                }
            }

            const value = to_ubyte(get_number_value(current_line.param1));

            if (current_dataseg_numdata > 0 && !dataseg_data[current_dataseg_numdata - 1].isaddr) {
                // extend existing data
                const last = dataseg_data[current_dataseg_numdata - 1];
                const datalen = last.datalen;

                ddata_extend(last, dbdup);

                if (dbdup === 1) {
                    last.data[datalen] = value;
                } else {
                    last.data.fill(value, datalen, datalen + dbdup);
                }

                last.datalen += dbdup;
            } else {
                // add data
                const d = new_ddata();
                d.isaddr = false;
                d.data = new Uint8Array(dbdup);
                d.datalen = dbdup;
                d.addr = "";

                d.data.fill(value);

                dataseg_data[current_dataseg_numdata] = d;
                current_dataseg_numdata++;
            }

            current_dataseg_offset += dbdup;

            continue;
        }

        if (current_line.word === "dinclude") {
            if (!input_reading_dataseg) {
                write_error("Dinclude outside dataseg");
                return 62;
            }

            if (current_dataseg_isuninitialized) {
                write_error("Dinclude inside uninitialized dataseg");
                return 63;
            }

            if (current_line.params === "") {
                write_error("Dinclude filename missing");
                return 64;
            }

            const fullpath = find_in_include_paths(current_line.params);

            if (fullpath === null) {
                write_error("Dinclude not found: " + current_line.params);
                return 65;
            }

            const filedata = fs.readFileSync(fullpath);
            const values = new Uint8Array(filedata.length);
            values.set(filedata);

            if (values.length > 0) {
                if (current_dataseg_numdata > 0 && !dataseg_data[current_dataseg_numdata - 1].isaddr) {
                    // extend existing data
                    const last = dataseg_data[current_dataseg_numdata - 1];
                    const datalen = last.datalen;

                    ddata_extend(last, values.length);

                    last.data.set(values, datalen);

                    last.datalen += values.length;
                } else {
                    // add data
                    const d = new_ddata();
                    d.isaddr = false;
                    d.data = values;
                    d.datalen = values.length;
                    d.addr = "";

                    dataseg_data[current_dataseg_numdata] = d;
                    current_dataseg_numdata++;
                }

                current_dataseg_offset += values.length;
            }

            continue;
        }

        if (current_line.word === "daddr") {
            if (!input_reading_dataseg) {
                write_error("Daddr outside dataseg");
                return 66;
            }

            if (current_dataseg_isuninitialized) {
                write_error("Daddr inside uninitialized dataseg");
                return 67;
            }

            if (current_line.param1 === "") {
                write_error("Daddr parameter missing");
                return 68;
            }

            if (current_line.param1 !== current_line.params) {
                write_error("Unknown aditional data after daddr: " + current_line.params);
                return 69;
            }

            let param;
            if (define_list.has(current_line.param1)) {
                param = define_list.get(current_line.param1);
            } else {
                param = current_line.param1;
            }

            if (current_dataseg_numdata > 0 && !dataseg_data[current_dataseg_numdata - 1].isaddr) {
                ddata_trim(dataseg_data[current_dataseg_numdata - 1]);
            }

            {
                const d = new_ddata();
                d.isaddr = true;
                d.datalen = 0;
                d.addr = param;

                dataseg_data[current_dataseg_numdata] = d;
                current_dataseg_numdata++;
            }

            current_dataseg_offset += 4;

            continue;
        }

        if (current_line.word === "dskip") {
            if (!input_reading_dataseg) {
                write_error("Dskip outside dataseg");
                return 70;
            }

            if (!current_dataseg_isuninitialized) {
                write_error("Dskip inside initialized dataseg");
                return 71;
            }

            if (current_line.param1 === "") {
                write_error("Dskip parameter missing");
                return 72;
            }

            if (!is_number(current_line.param1)) {
                write_error("Dskip parameter is not a number: " + current_line.param1);
                return 73;
            }

            if (current_line.param1 !== current_line.params) {
                write_error("Unknown aditional data after dskip: " + current_line.params);
                return 74;
            }

            const value = to_int(get_number_value(current_line.param1));

            if (value < 1) {
                write_error("Dskip parameter is less than 1: " + current_line.param1);
                return 75;
            }

            // the bytes of an uninitialized segment are never written to the
            // output, so only the length is tracked here (the D program also
            // allocates and zero fills the bytes)
            if (current_dataseg_numdata > 0) {
                // extend existing data
                dataseg_data[current_dataseg_numdata - 1].datalen += value;
            } else {
                // add data
                const d = new_ddata();
                d.isaddr = false;
                d.datalen = value;
                d.addr = "";

                dataseg_data[current_dataseg_numdata] = d;
                current_dataseg_numdata++;
            }

            current_dataseg_offset += value;

            continue;
        }

        if (current_line.word === "endd") {
            if (!input_reading_dataseg) {
                write_error("Endd outside dataseg");
                return 76;
            }

            if (current_line.param1 !== current_line.params) {
                write_error("Unknown aditional data after endd: " + current_line.params);
                return 77;
            }

            if (current_dataseg_offset === 0) {
                write_error("Empty dataseg: " + current_dataseg);
                return 78;
            }

            if (!current_dataseg_isuninitialized && current_dataseg_numdata > 0 && !dataseg_data[current_dataseg_numdata - 1].isaddr) {
                ddata_trim(dataseg_data[current_dataseg_numdata - 1]);
            }

            const newdataseg = dataseg_list.get(current_dataseg);

            newdataseg.labels = dataseg_labels.slice(0, current_dataseg_numlabels);
            newdataseg.data = dataseg_data.slice(0, current_dataseg_numdata);

            input_reading_dataseg = false;

            continue;
        }

        write_error("Unknown word: " + current_line.word);
        return 79;
    }

    if (input_reading_proc) {
        stderr_writeln("Missing end of proc");
        return 80;
    }

    if (input_reading_dataseg) {
        stderr_writeln("Missing end of datasegment");
        return 81;
    }

    for (const dataseg of dataseg_list.values()) {
        for (const data of dataseg.data) {
            if (data.isaddr) {
                if (!proc_list.has(data.addr) && !dlabel_list.has(data.addr)) {
                    stderr_writeln("Daddr not a proc nor a dlabel: " + data.addr);
                    return 82;
                }
            }
        }
    }

    if (output_preprocessed_file) {
        write_output();
        return 0;
    }

    // second pass

    if (pointer_size_64) {
        add_output_line("target datalayout = \"e-p:64:64-f64:64:64-n32:64\"");
    } else {
        add_output_line("target datalayout = \"e-p:32:32-f64:32:64-n32\"");
    }
    add_output_line("");
    add_output_line("%_cpu = type { i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, [8 x double], i64 }");

    add_output_line("");
    add_output_line("; data segments");
    for (const dataseg_name of sorted_keys(dataseg_list)) {
        const dataseg = dataseg_list.get(dataseg_name);

        const dataseg_type = [];
        const dataseg_values = [];
        for (let i = 0; i < dataseg.data.length; i++) {
            if (i > 0) {
                dataseg_type.push(", ");
                dataseg_values.push(", ");
            }
            if (dataseg.data[i].isaddr) {
                dataseg_type.push("i32");
                dataseg_values.push("i32 ");

                if (pointers_with_offset || (position_independent_code && pointer_size_64)) {
                    dataseg_values.push("0");
                    dataseg.addr_in_ctor = true;
                    create_ctor_function = true;
                } else if (proc_list.has(dataseg.data[i].addr)) {
                    dataseg_values.push("ptrtoint (" + ((no_tail_calls) ? "i8*" : "void") + "(%_cpu*)* @" + dataseg.data[i].addr + " to i32)");
                } else {
                    if (position_independent_code) {
                        const addrlabel = dlabel_list.get(dataseg.data[i].addr);

                        dataseg_values.push("ptrtoint (i8* getelementptr (" + get_load_type("i8") + " bitcast (%_" + addrlabel.dataseg_name + "* @" + addrlabel.dataseg_name + " to i8*), i32 " + addrlabel.offset + ") to i32)");
                    } else {
                        dataseg_values.push("ptrtoint (i8* @" + dataseg.data[i].addr + " to i32)");
                    }
                }
            } else {
                dataseg_type.push("[" + dataseg.data[i].datalen + " x i8]");
                dataseg_values.push("[" + dataseg.data[i].datalen + " x i8]");
                if (dataseg.isuninitialized) {
                    dataseg_values.push(" undef");
                } else {
                    dataseg_values.push(" c\"");
                    dataseg_values.push(data_to_string(dataseg.data[i].data, dataseg.data[i].datalen));
                    dataseg_values.push("\"");
                }
            }
        }

        add_output_line("%_" + dataseg_name + " = type <{ " + dataseg_type.join("") + " }>");
        add_output_line("@" + dataseg_name + " = private " + ((dataseg.isconstant && !dataseg.addr_in_ctor) ? "constant" : "global") + " %_" + dataseg_name + " <{ " + dataseg_values.join("") + " }>, align 4");

        for (const label of dataseg.labels) {
            if (!position_independent_code || label.isglobal) {
                add_output_line("@" + label.name + " = " + (label.isglobal ? "protected" : "private") + " alias " + get_load_type("i8") + " getelementptr (" + get_load_type("i8") + " bitcast (%_" + dataseg_name + "* @" + dataseg_name + " to i8*), i32 " + label.offset + ")");
            }
        }

        flush_output_lines();
    }

    add_output_line("");
    add_output_line("; external variables");
    for (const extern_name of sorted_keys(extern_list)) {
        add_output_line("@" + extern_name + " = external global i8");
    }

    add_output_line("");
    add_output_line("; external functions");
    for (const func_name of sorted_keys(func_list)) {
        const func = func_list.get(func_name);

        let func_args = "";
        for (let i = 0; i < func.params.length; i++) {
            let datatype;
            switch (func.params[i].type) {
                case PT_Cpu:
                    datatype = "%_cpu*";
                    break;
                case PT_Pointer:
                    datatype = "i8*";
                    break;
                default:
                    datatype = "i32";
                    break;
            }

            if (i > 0) {
                func_args += ",";
            }
            func_args += datatype;
        }

        add_output_line("declare ccc " + (func.has_return_value ? (func.return_value_is_pointer ? "i8*" : "i32") : "void") + " @" + func.real_name + "(" + func_args + ") nounwind");
    }

    add_output_line("");
    add_output_line("; external procedures");
    for (const proc_name of sorted_keys(proc_list)) {
        const proc = proc_list.get(proc_name);

        if (!proc.isexternal) continue;

        add_output_line("declare hidden fastcc " + ((no_tail_calls) ? "i8*" : "void") + " @" + proc_name + "(%_cpu*) nounwind");
    }

    add_output_line("");
    add_output_line("; intrinsics");
    if (used_ctlz_intrinsics) {
        add_output_line("declare i32 @llvm.ctlz.i32(i32, i1)");
    }
    if (used_bswap_intrinsics) {
        add_output_line("declare i32 @llvm.bswap.i32(i32)");
    }
    if (used_sqrt_intrinsics) {
        add_output_line("declare double @llvm.sqrt.f64(double)");
    }
    if (used_sin_intrinsics) {
        add_output_line("declare double @llvm.sin.f64(double)");
    }
    if (used_cos_intrinsics) {
        add_output_line("declare double @llvm.cos.f64(double)");
    }
    if (used_tan_intrinsics) {
        add_output_line("declare double @llvm.tan.f64(double)");
    }
    if (used_log_intrinsics) {
        add_output_line("declare double @llvm.log.f64(double)");
    }
    if (used_log10_intrinsics) {
        add_output_line("declare double @llvm.log10.f64(double)");
    }
    if (used_fabs_intrinsics) {
        add_output_line("declare double @llvm.fabs.f64(double)");
    }
    if (used_round_intrinsics) {
        add_output_line("declare double @llvm.round.f64(double)");
    }
    if (used_pow_intrinsics) {
        add_output_line("declare double @llvm.pow.f64(double, double)");
    }
    if (used_log2_intrinsics) {
        add_output_line("declare double @llvm.log2.f64(double)");
    }

    add_output_line("");
    add_output_line("; procedures");
    for (const proc_name of local_proc_names) {
        const proc = proc_list.get(proc_name);

        // output lines are only packed between procedures
        if (output_lines.length >= 65536) flush_output_lines();

        add_output_line("define " + ((proc.isglobal) ? "protected" : ((proc.ispublic) ? "hidden" : "private")) + " fastcc " + ((no_tail_calls) ? "i8*" : "void") + " @" + proc_name + "(%_cpu* %cpu) nounwind {");

        if (keep_going) {
            // not in the original
            const mark = output_lines.length;
            const mark_num = num_output_lines;

            if (proc.failed) {
                current_proc = proc_name;
                write_error2("Procedure skipped because of errors in the first pass");
                keep_going_failures++;
                add_trap_body();
            } else if (!process_proc_body(proc_name)) {
                output_lines.length = mark;
                num_output_lines = mark_num;
                keep_going_failures++;
                add_trap_body();
            }
        } else if (!process_proc_body(proc_name)) {
            return 79;
        }

        add_output_line("}");

        if (proc.isglobal) {
            if (return_procedure === "") {
                return_procedure = "__return_procedure";
                if (no_tail_calls) {
                    add_output_line("define private fastcc i8* @" + return_procedure + "(%_cpu* %cpu) nounwind {");
                    add_output_line("ret i8* null");
                } else {
                    add_output_line("define private fastcc void @" + return_procedure + "(%_cpu* %cpu) nounwind {");
                    add_output_line("ret void");
                }
                add_output_line("}");
            }

            if (no_tail_calls && dispatcher_procedure === "") {
                dispatcher_procedure = "__dispatcher_procedure";
                add_output_line("define private fastcc void @" + dispatcher_procedure + "(%_cpu* %cpu, i8*(%_cpu*)* %proc) nounwind {");

                const aligntproc = ", align " + ((pointer_size_64) ? "8" : "4");
                add_output_line("%tproc = alloca i8*(%_cpu*)*" + aligntproc);

                add_output_line("%1 = getelementptr " + get_load_type("%_cpu") + " %cpu, i32 0, i32 " + register_numbers_str.get("esp"));
                add_output_line("%2 = load " + get_load_type("i32") + " %1, align 4");
                add_output_line("%3 = sub i32 %2, 4");
                add_output_line("store i32 %3, i32* %1, align 4");

                procedure_optimization_level = 2;
                temporary_register_index = 3;
                for (let i = 0; i < num_regs64; i++) {
                    register64_state[i] = RS_Empty;
                }

                const r4 = get_int32_to_ptr("%3", "i32");
                const r5 = get_addr_to_int32("@" + return_procedure, ((no_tail_calls) ? "i8*" : "void") + "(%_cpu*)");
                add_output_line("store i32 " + r5 + ", i32* " + r4 + ", align 4");

                add_output_line("store i8*(%_cpu*)* %proc, i8*(%_cpu*)** %tproc" + aligntproc);
                add_output_line("br label %l_1");

                add_output_line("l_1:");
                const r6 = get_new_temporary_register();
                const r7 = get_new_temporary_register();
                const r8 = get_new_temporary_register();
                const r9 = get_new_temporary_register();
                add_output_line(r6 + " = load " + get_load_type("i8*(%_cpu*)*") + " %tproc" + aligntproc);
                add_output_line(r7 + " = call fastcc i8* " + r6 + "(%_cpu* %cpu) nounwind");
                add_output_line(r8 + " = bitcast i8* " + r7 + " to i8*(%_cpu*)*");
                add_output_line("store i8*(%_cpu*)* " + r8 + ", i8*(%_cpu*)** %tproc" + aligntproc);
                add_output_line(r9 + " = icmp eq i8* " + r7 + ", null");
                add_output_line("br i1 " + r9 + ", label %l_2, label %l_1");
                add_output_line("l_2:");

                add_output_line("ret void");
                add_output_line("}");
            }

            add_output_line("define protected ccc void @" + proc.global_name + "(%_cpu* %cpu) nounwind {");

            if (no_tail_calls) {
                add_output_line("tail call fastcc void @" + dispatcher_procedure + "(%_cpu* %cpu, i8*(%_cpu*)* @" + proc_name + ") nounwind");
            } else {
                add_output_line("%1 = getelementptr " + get_load_type("%_cpu") + " %cpu, i32 0, i32 " + register_numbers_str.get("esp"));
                add_output_line("%2 = load " + get_load_type("i32") + " %1, align 4");
                add_output_line("%3 = sub i32 %2, 4");
                add_output_line("store i32 %3, i32* %1, align 4");

                procedure_optimization_level = 2;
                temporary_register_index = 3;
                for (let i = 0; i < num_regs64; i++) {
                    register64_state[i] = RS_Empty;
                }

                const r4 = get_int32_to_ptr("%3", "i32");
                const r5 = get_addr_to_int32("@" + return_procedure, ((no_tail_calls) ? "i8*" : "void") + "(%_cpu*)");
                add_output_line("store i32 " + r5 + ", i32* " + r4 + ", align 4");

                add_output_line("call fastcc void @" + proc_name + "(%_cpu* %cpu) nounwind");
            }

            add_output_line("ret void");
            add_output_line("}");
        }
    }

    if (pointers_with_offset) {
        add_output_line("");
        add_output_line("; pointer initialization");
        add_output_line("@ptr_initialize_pointers = common global void(i64)* null, align 8");
    }

    if (create_ctor_function) {
        add_output_line("");
        add_output_line("; ctor");
        add_output_line("%_ctors = type { i32, void ()*, i8* }");
        add_output_line("@llvm.global_ctors = appending global [1 x %_ctors] [%_ctors { i32 65535, void ()* @__ctor, i8* null }]");
        add_output_line("");
        if (pointers_with_offset) {
            add_output_line("@ptr_prev_init_pointers = private global void(i64)* null, align 8");
            add_output_line("");
            add_output_line("define private ccc void @initialize_pointers(i64 %ptrofs) nounwind {");
            add_output_line("%1 = trunc i64 %ptrofs to i32");

            procedure_optimization_level = 2;
            temporary_register_index = 1;
            for (let i = 0; i < num_regs64; i++) {
                register64_state[i] = RS_Empty;
            }
        } else {
            add_output_line("define private void @__ctor() nounwind {");
        }

        for (const dataseg_name of sorted_keys(dataseg_list)) {
            const dataseg = dataseg_list.get(dataseg_name);

            if (!dataseg.addr_in_ctor) continue;

            let dataseg_offset = 0;
            for (let i = 0; i < dataseg.data.length; i++) {
                if (!dataseg.data[i].isaddr) {
                    dataseg_offset += dataseg.data[i].datalen;
                    continue;
                }

                let store_value;
                if (proc_list.has(dataseg.data[i].addr)) {
                    store_value = "ptrtoint (" + ((no_tail_calls) ? "i8*" : "void") + "(%_cpu*)* @" + dataseg.data[i].addr + " to i32)";
                } else {
                    if (position_independent_code) {
                        const addrlabel = dlabel_list.get(dataseg.data[i].addr);

                        store_value = "ptrtoint (i8* getelementptr (" + get_load_type("i8") + " bitcast (%_" + addrlabel.dataseg_name + "* @" + addrlabel.dataseg_name + " to i8*), i32 " + addrlabel.offset + ") to i32)";
                    } else {
                        store_value = "ptrtoint (i8* @" + dataseg.data[i].addr + " to i32)";
                    }
                }

                const ptr_value = "bitcast (i8* getelementptr (" + get_load_type("i8") + " bitcast (%_" + dataseg_name + "* @" + dataseg_name + " to i8*), i32 " + dataseg_offset + ") to i32*)";

                const align_value = (dataseg_offset % 4 === 0) ? 4 : ((dataseg_offset % 2 === 0) ? 2 : 1);

                if (pointers_with_offset) {
                    const r1 = get_new_temporary_register();
                    add_output_line(r1 + " = sub i32 " + store_value + ", %1");
                    add_output_line("store i32 " + r1 + ", i32* " + ptr_value + ", align " + align_value);
                } else {
                    add_output_line("store i32 " + store_value + ", i32* " + ptr_value + ", align " + align_value);
                }

                dataseg_offset += 4;
            }
        }

        if (pointers_with_offset) {
            const r2 = get_new_temporary_register();
            const r3 = get_new_temporary_register();
            add_output_line(r2 + " = load void(i64)*, void(i64)** @ptr_prev_init_pointers, align 8");
            add_output_line(r3 + " = icmp eq void(i64)* " + r2 + ", null");
            add_output_line("br i1 " + r3 + ", label %l_2, label %l_1");
            add_output_line("l_1:");
            add_output_line("tail call ccc void " + r2 + "(i64 %ptrofs) nounwind");
            add_output_line("ret void");
            add_output_line("l_2:");
            add_output_line("ret void");
            add_output_line("}");
            add_output_line("");
            add_output_line("define private void @__ctor() nounwind {");
            add_output_line("%1 = load void(i64)*, void(i64)** @ptr_initialize_pointers, align 8");
            add_output_line("store void(i64)* %1, void(i64)** @ptr_prev_init_pointers, align 8");
            add_output_line("store void(i64)* @initialize_pointers, void(i64)** @ptr_initialize_pointers, align 8");
        }
        add_output_line("ret void");
        add_output_line("}");
    }

    if (keep_going && keep_going_failures !== 0) {
        // not in the original
        add_output_line("");
        add_output_line("; --keep-going: " + keep_going_failures + " procedure(s) replaced with a trap");
        add_output_line("declare void @llvm.trap()");
        stderr_writeln("--keep-going: " + keep_going_failures + " procedure(s) replaced with a trap");
    }

    write_output();
    return 0;
}

let exit_code;
try {
    exit_code = main(process.argv.slice(1));
} catch (e) {
    if (e instanceof DException) {
        // an uncaught exception in the D program: message and exit code 1
        stderr_writeln(e.message);
        exit_code = 1;
    } else {
        throw e;
    }
}
process.exitCode = exit_code;
