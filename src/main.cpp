#include "cli.hpp"
#include "core/mapped_file.hpp"
#include "engine/unpacker.hpp"
#include "formats/archive.hpp"
#include "formats/detector.hpp"
#include "formats/image.hpp"
#include "tui/archive_view.hpp"
#include "tui/hex_view.hpp"
#include "tui/tui_include.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <format>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

namespace {

void run_text_pager(std::span<const uint8_t> data, std::string_view title) {
    prism::tui::TextPager pager(data);
    size_t top_line = 0;
    size_t left_col = 0;

    pager.render(top_line, left_col, title);

    while (true) {
        auto event = prism::tui::read_key();
        auto term_size = prism::tui::get_terminal_size();
        size_t content_rows = (term_size.rows > 1) ? term_size.rows - 1 : 1;
        size_t max_top = pager.max_top_line(content_rows);

        if (event.key == prism::tui::Key::Resize) {
            top_line = std::min(top_line, max_top);
            size_t max_col = pager.max_left_col(term_size.cols);
            left_col = std::min(left_col, max_col);
            pager.render(top_line, left_col, title);
            continue;
        }

        if (event.is_char('q') || event.key == prism::tui::Key::Escape || event.key == prism::tui::Key::Backspace) {
            break;
        }

        if (event.is_char('j') || event.key == prism::tui::Key::ArrowDown) {
            if (top_line < max_top) {
                ++top_line;
                pager.render(top_line, left_col, title);
            }
        } else if (event.is_char('k') || event.key == prism::tui::Key::ArrowUp) {
            if (top_line > 0) {
                --top_line;
                pager.render(top_line, left_col, title);
            }
        } else if (event.is_char('l') || event.key == prism::tui::Key::ArrowRight) {
            size_t max_col = pager.max_left_col(term_size.cols);
            if (left_col < max_col) {
                left_col = std::min(left_col + 8, max_col);
                pager.render(top_line, left_col, title);
            }
        } else if (event.is_char('h') || event.key == prism::tui::Key::ArrowLeft) {
            left_col = (left_col >= 8) ? left_col - 8 : 0;
            pager.render(top_line, left_col, title);
        } else if (event.key == prism::tui::Key::PageDown || event.is_char(' ')) {
            top_line = std::min(top_line + content_rows, max_top);
            pager.render(top_line, left_col, title);
        } else if (event.key == prism::tui::Key::PageUp) {
            top_line = (top_line > content_rows) ? top_line - content_rows : 0;
            pager.render(top_line, left_col, title);
        } else if (event.is_char('g') || event.key == prism::tui::Key::Home) {
            top_line = 0;
            left_col = 0;
            pager.render(top_line, left_col, title);
        } else if (event.is_char('G') || event.key == prism::tui::Key::End) {
            top_line = max_top;
            pager.render(top_line, left_col, title);
        }
    }
}

void run_hex_viewer(std::span<const uint8_t> data, std::string_view title) {
    prism::tui::HexView hex(data);
    size_t top_row = 0;

    hex.render(top_row, title);

    while (true) {
        auto event = prism::tui::read_key();
        auto term_size = prism::tui::get_terminal_size();
        size_t content_rows = (term_size.rows > 2) ? term_size.rows - 2 : 1;
        size_t max_top = hex.max_top_row(content_rows);

        if (event.key == prism::tui::Key::Resize) {
            top_row = std::min(top_row, max_top);
            hex.render(top_row, title);
            continue;
        }

        if (event.is_char('q') || event.key == prism::tui::Key::Escape || event.key == prism::tui::Key::Backspace) {
            break;
        }

        if (event.is_char('j') || event.key == prism::tui::Key::ArrowDown) {
            if (top_row < max_top) {
                ++top_row;
                hex.render(top_row, title);
            }
        } else if (event.is_char('k') || event.key == prism::tui::Key::ArrowUp) {
            if (top_row > 0) {
                --top_row;
                hex.render(top_row, title);
            }
        } else if (event.key == prism::tui::Key::PageDown || event.is_char(' ')) {
            top_row = std::min(top_row + content_rows, max_top);
            hex.render(top_row, title);
        } else if (event.key == prism::tui::Key::PageUp) {
            top_row = (top_row > content_rows) ? top_row - content_rows : 0;
            hex.render(top_row, title);
        } else if (event.is_char('g') || event.key == prism::tui::Key::Home) {
            top_row = 0;
            hex.render(top_row, title);
        } else if (event.is_char('G') || event.key == prism::tui::Key::End) {
            top_row = max_top;
            hex.render(top_row, title);
        }
    }
}

void run_archive_explorer(std::span<const uint8_t> archive_data,
                          std::span<const prism::formats::ArchiveEntry> entries,
                          bool is_zip,
                          std::string_view archive_name) {
    prism::tui::ArchiveView view(entries, is_zip);
    size_t selected = 0;
    size_t top = 0;
    std::string notice;

    auto adjust_viewport = [&](size_t list_rows) {
        size_t total = view.visible_count();
        if (total == 0) {
            selected = 0;
            top = 0;
            return;
        }
        if (selected >= total) {
            selected = total - 1;
        }
        if (selected < top) {
            top = selected;
        } else if (list_rows > 0 && selected >= top + list_rows) {
            top = selected - list_rows + 1;
        }
    };

    view.render(selected, top, archive_name, notice);

    while (true) {
        auto event = prism::tui::read_key();
        auto term_size = prism::tui::get_terminal_size();
        size_t list_rows = (term_size.rows > 2) ? term_size.rows - 2 : 1;

        if (event.key == prism::tui::Key::Resize) {
            adjust_viewport(list_rows);
            view.render(selected, top, archive_name, notice);
            continue;
        }

        if (event.is_char('q') || event.key == prism::tui::Key::Escape) {
            break;
        }

        notice.clear();
        size_t total = view.visible_count();
        if (total == 0) {
            continue;
        }

        if (event.is_char('j') || event.key == prism::tui::Key::ArrowDown) {
            if (selected + 1 < total) {
                ++selected;
                adjust_viewport(list_rows);
                view.render(selected, top, archive_name);
            }
        } else if (event.is_char('k') || event.key == prism::tui::Key::ArrowUp) {
            if (selected > 0) {
                --selected;
                adjust_viewport(list_rows);
                view.render(selected, top, archive_name);
            }
        } else if (event.is_char('l') || event.key == prism::tui::Key::ArrowRight) {
            if (view.expand(selected)) {
                adjust_viewport(list_rows);
                view.render(selected, top, archive_name);
            }
        } else if (event.is_char('h') || event.key == prism::tui::Key::ArrowLeft) {
            if (auto new_sel = view.collapse_or_jump_parent(selected)) {
                selected = *new_sel;
                adjust_viewport(list_rows);
                view.render(selected, top, archive_name);
            }
        } else if (event.key == prism::tui::Key::PageDown || event.is_char(' ')) {
            selected = std::min(selected + list_rows, total - 1);
            adjust_viewport(list_rows);
            view.render(selected, top, archive_name);
        } else if (event.key == prism::tui::Key::PageUp) {
            selected = (selected > list_rows) ? selected - list_rows : 0;
            adjust_viewport(list_rows);
            view.render(selected, top, archive_name);
        } else if (event.is_char('g') || event.key == prism::tui::Key::Home) {
            selected = 0;
            top = 0;
            view.render(selected, top, archive_name);
        } else if (event.is_char('G') || event.key == prism::tui::Key::End) {
            selected = total - 1;
            adjust_viewport(list_rows);
            view.render(selected, top, archive_name);
        } else if (event.is_char('e')) {
            if (view.is_directory(selected)) {
                notice = "Select a file to extract (use 'e' on a file)";
                view.render(selected, top, archive_name, notice);
                continue;
            }

            const auto* entry = view.entry_at(selected);
            if (!entry) continue;

            auto dest_dir = std::filesystem::current_path();
            auto res = is_zip
                ? prism::engine::extract_zip_entry(archive_data, *entry, dest_dir, false)
                : prism::engine::extract_tar_entry(archive_data, *entry, dest_dir, false);

            if (res.ok) {
                notice = std::format("Extracted '{}' ({} B)",
                                     res.output_path.filename().string(),
                                     res.bytes_written);
            } else {
                notice = std::format("Extract error: {}", res.error);
            }
            view.render(selected, top, archive_name, notice);
        } else if (event.is_char('x')) {
            if (view.is_directory(selected)) {
                notice = "Select a file to inspect in Hex";
                view.render(selected, top, archive_name, notice);
                continue;
            }

            const auto* entry = view.entry_at(selected);
            if (!entry) continue;

            auto extracted = is_zip
                ? prism::formats::read_zip_entry(archive_data, *entry)
                : prism::formats::read_tar_entry(archive_data, *entry);

            if (!extracted) {
                notice = "Cannot read entry (unsupported compression or corrupt)";
                view.render(selected, top, archive_name, notice);
                continue;
            }

            std::string inner_title = std::format("{} :: {}", archive_name, entry->path);
            run_hex_viewer(extracted->span(), inner_title);
            view.render(selected, top, archive_name);
        } else if (event.key == prism::tui::Key::Enter) {
            if (view.is_directory(selected)) {
                view.toggle_expand(selected);
                adjust_viewport(list_rows);
                view.render(selected, top, archive_name);
                continue;
            }

            const auto* entry = view.entry_at(selected);
            if (!entry) continue;

            auto extracted = is_zip
                ? prism::formats::read_zip_entry(archive_data, *entry)
                : prism::formats::read_tar_entry(archive_data, *entry);

            if (!extracted) {
                notice = "Cannot read entry (unsupported compression or corrupt)";
                view.render(selected, top, archive_name, notice);
                continue;
            }

            auto content = extracted->span();
            auto inner_type = prism::formats::detect_file_type(content);
            std::string inner_title = std::format("{} :: {}", archive_name, entry->path);

            if (inner_type == prism::formats::FileType::PlainText) {
                run_text_pager(content, inner_title);
                view.render(selected, top, archive_name);
            } else if (prism::formats::is_image(inner_type)) {
                auto img = prism::formats::parse_image(content, inner_type);
                notice = img ? std::format("[{}] {}x{} px ({:.1f} MP, {})",
                                           img->format_name, img->width, img->height,
                                           img->megapixels(), img->color_model)
                             : "Image header unreadable";
                view.render(selected, top, archive_name, notice);
            } else {
                run_hex_viewer(content, inner_title);
                view.render(selected, top, archive_name);
            }
        }
    }
}

} // namespace

int main(int argc, char* argv[]) {
    auto options = prism::cli::parse(argc, argv);

    switch (options.action) {
        case prism::cli::Action::PrintHelp:
            prism::cli::print_help(argv[0]);
            return 0;

        case prism::cli::Action::PrintVersion:
            prism::cli::print_version();
            return 0;

        case prism::cli::Action::Error:
            std::cerr << "Error: " << options.error_message << "\n\n";
            prism::cli::print_help(argv[0]);
            return 1;

        case prism::cli::Action::Run:
            try {
                prism::core::MappedFile file(options.file_path);

                if (file.empty()) {
                    std::cout << "[File is completely empty]\n";
                    return 0;
                }

                auto file_type = prism::formats::detect_file_type(file.span());
                auto type_name = prism::formats::file_type_to_string(file_type);
                std::string file_display_name = options.file_path.filename().string();

                bool is_supported_archive = (file_type == prism::formats::FileType::Tar ||
                                             file_type == prism::formats::FileType::Zip);

                if (options.in_place && !is_supported_archive) {
                    std::cerr << "Error: --in-place is only supported for TAR and ZIP archives.\n";
                    return 1;
                }

                if (options.hex_mode) {
                    std::string title = std::format("{} [{}]", file_display_name, type_name);
                    prism::tui::RawModeGuard guard;
                    prism::tui::TextPager screen_ctrl({});
                    screen_ctrl.enter_alternate_screen();

                    run_hex_viewer(file.span(), title);

                    screen_ctrl.leave_alternate_screen();
                    return 0;
                }

                if (prism::formats::is_image(file_type)) {
                    auto img = prism::formats::parse_image(file.span(), file_type);

                    std::cout << "\n  💎 prism Image Inspector\n";
                    std::cout << "  ──────────────────────────────────────────────────\n";
                    std::cout << std::format("  File:         {}\n", file_display_name);
                    std::cout << std::format("  Format:       {}\n", img ? img->format_name : "Unknown Image");
                    std::cout << std::format("  File Size:    {} bytes\n", file.size());

                    if (img) {
                        std::cout << std::format("  Resolution:   {} x {} px\n", img->width, img->height);
                        std::cout << std::format("  Megapixels:   {:.2f} MP\n", img->megapixels());
                        std::cout << std::format("  Color Model:  {}\n", img->color_model);
                        std::cout << std::format("  Bit Depth:    {}-bit per channel\n", img->bit_depth);
                        std::cout << std::format("  Channels:     {}\n", img->channels);
                    } else {
                        std::cout << "  [Failed to parse image header: corrupt or truncated]\n";
                    }

                    std::cout << "  ──────────────────────────────────────────────────\n\n";
                    return 0;
                }

                if (is_supported_archive) {
                    bool is_zip = (file_type == prism::formats::FileType::Zip);
                    auto entries = is_zip ? prism::formats::parse_zip(file.span())
                                          : prism::formats::parse_tar(file.span());

                    if (options.in_place) {
                        auto dest_dir = std::filesystem::current_path() /
                                        (options.file_path.stem().string() + "_unpacked");

                        std::cout << "\n  ⚠️  WARNING: Destructive In-Place Unpacking Mode!\n";
                        std::cout << "  ──────────────────────────────────────────────────────────\n";
                        std::cout << std::format("  Archive:     {} ({} bytes)\n", file_display_name, file.size());
                        std::cout << std::format("  Destination: {}\n", dest_dir.string());
                        std::cout << "  Mode:        Blocks of the original archive will be DEALLOCATED\n"
                                  << "               (hole-punched) on the fly to save disk space.\n"
                                  << "               The original archive will be DESTROYED!\n";
                        std::cout << "  ──────────────────────────────────────────────────────────\n";
                        std::cout << "  Are you sure you want to continue? [y/N]: ";

                        std::string confirm;
                        std::getline(std::cin, confirm);
                        if (confirm != "y" && confirm != "Y") {
                            std::cout << "  Aborted. Archive was NOT modified.\n\n";
                            return 0;
                        }

                        auto stats = prism::engine::unpack_in_place(
                            options.file_path, file.span(), entries, is_zip, dest_dir
                        );

                        if (!stats.ok) {
                            std::cerr << "\n  ❌ In-place unpack failed: " << stats.error << "\n\n";
                            return 1;
                        }

                        size_t freed = (stats.disk_bytes_before > stats.disk_bytes_after)
                                           ? (stats.disk_bytes_before - stats.disk_bytes_after)
                                           : 0;

                        std::cout << "\n  ✅ In-Place Unpacking Complete!\n";
                        std::cout << "  ──────────────────────────────────────────────────────────\n";
                        std::cout << std::format("  Files extracted:    {} (Dirs: {})\n", stats.files_extracted, stats.dirs_created);
                        std::cout << std::format("  FS Block Size:      {} bytes\n", stats.fs_block_size);
                        std::cout << std::format("  Hole-punch calls:   {}\n", stats.punch_calls);
                        std::cout << std::format("  Disk usage BEFORE:  {} bytes\n", stats.disk_bytes_before);
                        std::cout << std::format("  Disk usage AFTER:   {} bytes\n", stats.disk_bytes_after);
                        std::cout << std::format("  Disk space freed:   {} bytes\n", freed);
                        std::cout << "  ──────────────────────────────────────────────────────────\n\n";
                        return 0;
                    }

                    prism::tui::RawModeGuard guard;
                    prism::tui::TextPager screen_ctrl({});
                    screen_ctrl.enter_alternate_screen();

                    std::string title = std::format("{} [{}]", file_display_name, type_name);
                    run_archive_explorer(file.span(), entries, is_zip, title);

                    screen_ctrl.leave_alternate_screen();
                    return 0;
                }

                if (file_type != prism::formats::FileType::PlainText) {
                    std::string title = std::format("{} [{}]", file_display_name, type_name);
                    prism::tui::RawModeGuard guard;
                    prism::tui::TextPager screen_ctrl({});
                    screen_ctrl.enter_alternate_screen();

                    run_hex_viewer(file.span(), title);

                    screen_ctrl.leave_alternate_screen();
                    return 0;
                }

                std::string title = std::format("{} [{}]", file_display_name, type_name);

                prism::tui::RawModeGuard guard;
                prism::tui::TextPager screen_ctrl({});
                screen_ctrl.enter_alternate_screen();

                run_text_pager(file.span(), title);

                screen_ctrl.leave_alternate_screen();

            } catch (const std::system_error& e) {
                const auto code = e.code();

                if (code == std::errc::permission_denied) {
                    std::cerr << "Error: Permission denied. You do not have read access to '"
                              << options.file_path.string() << "'.\n";
                } else if (code == std::errc::no_such_file_or_directory) {
                    std::cerr << "Error: File not found: '"
                              << options.file_path.string() << "'.\n";
                } else if (code == std::errc::is_a_directory) {
                    std::cerr << "Error: '" << options.file_path.string()
                              << "' is a directory, not a regular file.\n";
                } else if (code == std::errc::inappropriate_io_control_operation) {
                    std::cerr << "Error: prism requires an interactive terminal (TTY).\n";
                } else {
                    std::cerr << "System Error: " << e.what() << "\n";
                }
                return 1;
            } catch (const std::exception& e) {
                std::cerr << "Fatal Error: " << e.what() << "\n";
                return 1;
            }
            break;
    }

    return 0;
}