set(sample_revision 6927e3f720516e33929f0361d564a2c075f4b3d2)
set(sample_root "https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Assets/${sample_revision}/Models")
set(sample_directory "${CMAKE_CURRENT_BINARY_DIR}/Assets")
file(MAKE_DIRECTORY "${sample_directory}")
file(WRITE "${sample_directory}/ATTRIBUTION.md" "# Khronos glTF sample assets\n\n")

# An optional fifth argument names the variant file when there is no glTF-Binary.
function(fetch_sample name credit hash license_hash)
    set(variant "glTF-Binary/${name}.glb")
    if (ARGC GREATER 4)
        set(variant "${ARGV4}")
    endif ()
    get_filename_component(variant_name "${variant}" NAME)
    download_sample("${name}/${variant}" "${variant_name}" ${hash})
    attribute_sample(${name} "${credit}" ${license_hash})
endfunction()

function(attribute_sample name credit license_hash)
    set(url "${sample_root}/${name}")
    set(license "${sample_directory}/${name}.md")
    download_sample("${name}/LICENSE.md" "${name}.md" ${license_hash})
    file(READ "${license}" terms)
    file(APPEND "${sample_directory}/ATTRIBUTION.md"
            "## [${name}](${url}/README.md) — ${credit}\n\n${terms}\n\n")
endfunction()

function(sample_file_matches path hash result)
    set(matches FALSE)
    if (EXISTS "${path}")
        file(SHA256 "${path}" actual_hash)
        if (actual_hash STREQUAL hash)
            set(matches TRUE)
        endif ()
    endif ()
    set(${result} ${matches} PARENT_SCOPE)
endfunction()

# Puts one file of the sample repository in the test assets: the copy already
# there, one from the shared cache under CPM_SOURCE_CACHE, or a download, tried
# again after each pause, as GitHub refuses some of a burst of requests.
function(download_sample source target hash)
    set(path "${sample_directory}/${target}")
    sample_file_matches("${path}" ${hash} present)
    if (present)
        return()
    endif ()

    get_filename_component(parent "${path}" DIRECTORY)
    file(MAKE_DIRECTORY "${parent}")

    if (CPM_SOURCE_CACHE)
        set(cached "${CPM_SOURCE_CACHE}/khronos-samples/${hash}")
        sample_file_matches("${cached}" ${hash} in_cache)
        if (in_cache)
            file(COPY_FILE "${cached}" "${path}")
            return()
        endif ()
    endif ()

    # Not EXPECTED_HASH, whose failure would end the configure at once.
    set(partial "${path}.partial")
    foreach (pause 2 5 15 30 60 0)
        file(DOWNLOAD "${sample_root}/${source}" "${partial}"
                INACTIVITY_TIMEOUT 30 STATUS status LOG log)
        sample_file_matches("${partial}" ${hash} downloaded)
        if (downloaded)
            break()
        endif ()
        file(REMOVE "${partial}")

        list(GET status 0 error_code)
        list(GET status 1 problem)
        if (error_code EQUAL 0)
            set(problem "its SHA256 is not ${hash}")
        endif ()
        string(REGEX MATCHALL "HTTP/[0-9.]+ [0-9][0-9][0-9]" responses "${log}")
        if (responses)
            list(GET responses -1 response)
        else ()
            set(response "no HTTP response")
        endif ()

        if (pause)
            message(STATUS "Sample ${source}: ${response}, ${problem}; "
                    "trying again in ${pause} s")
            execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep ${pause})
        endif ()
    endforeach ()

    if (NOT downloaded)
        message(FATAL_ERROR "Could not download the sample ${source}: "
                "${response}, ${problem}\n${sample_root}/${source}")
    endif ()
    file(RENAME "${partial}" "${path}")

    # Renamed into place, so another configure never reads half a file. The
    # cache only saves downloads: failing to write it is not an error.
    if (CPM_SOURCE_CACHE)
        string(RANDOM LENGTH 12 suffix)
        file(MAKE_DIRECTORY "${CPM_SOURCE_CACHE}/khronos-samples" RESULT ignored)
        file(COPY_FILE "${path}" "${cached}.${suffix}" RESULT ignored)
        file(RENAME "${cached}.${suffix}" "${cached}" RESULT ignored)
        file(REMOVE "${cached}.${suffix}")
    endif ()
endfunction()

# Files of one variant of a model, fetched into the given directory of the
# test assets without attributing it: pairs of file name and hash follow.
function(fetch_sample_variant name variant directory)
    set(files ${ARGN})
    list(LENGTH files count)
    math(EXPR last "${count} - 1")
    foreach (index RANGE 0 ${last} 2)
        math(EXPR hash_index "${index} + 1")
        list(GET files ${index} file_name)
        list(GET files ${hash_index} hash)
        download_sample("${name}/${variant}/${file_name}"
                "${directory}/${file_name}" ${hash})
    endforeach ()
endfunction()

# A model whose variant is several files (a .gltf beside its .bin and images),
# fetched into a directory of the model's name: pairs of file name and hash
# follow the variant directory.
function(fetch_sample_files name credit license_hash variant)
    fetch_sample_variant(${name} ${variant} ${name} ${ARGN})
    attribute_sample(${name} "${credit}" ${license_hash})
endfunction()

fetch_sample(Box "© 2017 Cesium"
        ed52f7192b8311d700ac0ce80644e3852cd01537e4d62241b9acba023da3d54e
        2759bbffe3b8aebe789958875a098045fe4039eb3e2291ef0fd09c65994bdddc)
fetch_sample(Avocado "Microsoft, 2017"
        ccc9c3ce56423720b09399c2351537207cd5a65f859f9e6e2f30922762f3abd4
        56357fc8277990d763480c4207551cd1f4d58451c6ea5f16d9fdb7d2fa7eb00c)
fetch_sample(SimpleSkin "© 2017 Public (CC0)"
        7d0c3f48d0510d101269cb4fdd3ee035eaada0e04809a0899e0b4cfe8c38e68f
        92caa6f47943c19aaaf413af6e2c201d8dbeebf91e643166edf63b262f988c38
        glTF-Embedded/SimpleSkin.gltf)
fetch_sample(RiggedSimple "© 2017 Cesium"
        3a79dabb67bb0cd598a18d08b954d9d357c27c30672f82ef5d3f4e7fe6ca3401
        4343fbd97e5ecfc4c872a85cb1d755a3006f8848e15135fd6c4534839909bdbb)
fetch_sample(AnimatedMorphCube "© 2017 Public (CC0)"
        214ee56160a50dbf22543a1d66dbf860986e87f0efac3d89feac1359d0e6aeab
        158a0614b84cd26077483730bd105ee62d5a8db2a7e4267db911c77a2ee0717c)
fetch_sample(CesiumMan "© 2017 Cesium"
        b7001eaeea8254bd44773bcd247e78696d94169388fbb2a1800fc69434e777d9
        709e02749c7c904c480d98f883cae63046f589031b5f22249544b13c159eedf6)
fetch_sample(Fox "© 2014 Public (CC0), rigging and animation © 2014 tomkranis, glTF conversion © 2017 AsoboStudio and scurest (CC-BY 4.0)"
        d97044e701822bac5a62696459b27d7b375aada5de8574ed4362edbba94771f7
        9ddaa2edd6a8f72117eec9709d38cd7d284f61f77752d342c32c828e61f78eae)
fetch_sample(MorphStressTest "© 2021 Analytical Graphics, Inc., by Ed Mackey (CC-BY 4.0)"
        005f1d9dd938c553a506d6bf3d21830fc3f2ec3a199d9332e9a625baf7342bef
        7f77d7751fb91d2e07899147ac1a4aaa380768dd1ec3d3716765591c59209750)

# The Phase 3 material models. DamagedHelmet (part CC-BY-NC 4.0) and Duck (SCEA
# Shared Source) are left out: only CC0 and CC-BY models are fetched.
fetch_sample(BoxTextured "© 2017 Cesium (CC-BY 4.0)"
        b510eca2e2ef33f62f9ed57d6e7ce2d10ebb2bdebc4a8e59d347719ba81abdf4
        2dc0e20b0847f06c8156878facbd3521ca6876451a6a807cc398545d9d0a83dd)
fetch_sample(MetalRoughSpheres "© 2017 Analytical Graphics, Inc., by Ed Mackey (CC-BY 4.0)"
        450c05557b0823a10835e32c05caf77a7b175eba94516555c1c9bb084f563f01
        3fb5f670bda1b4a02382c61a92cfd3f85ff744dffa3cd203ec0fc734ab8623fc)
fetch_sample(NormalTangentMirrorTest "© 2018 Analytical Graphics, Inc., by Ed Mackey (CC-BY 4.0)"
        31ce5f3c873fc55531a17ccacf001e3d1d482a508695aa826fa79cc196e0ce78
        048b704438cc7ece1920d7593931b6742bd8796ca97dd27a8a848e97e9d90eb5)
fetch_sample(AlphaBlendModeTest "© 2018 Analytical Graphics, Inc., by Ed Mackey (CC-BY 4.0)"
        37c3577d143071b42dd46e9d942b157837eb25c6340112171d7faecaa987b14e
        9f7fca74f2c1da063520099e41854e237cd0874a7a0bcfb5b93f1d0e6d9ce268)
fetch_sample_files(TextureTransformTest "© 2018 Microsoft (CC0)"
        93e698e0f4c7bca4f51e71a3b989acc488be5e069ed724074ae58947ced3ff83
        glTF
        TextureTransformTest.gltf c22c8c6c96c0ea4bcbb9b47ea245a093c5ef59acc5fd425effa4c00da4cdf164
        TextureTransformTest.bin d0cdd23f2fa0996a0db99d4932fb9912a51a34e27c8bf832d072dc856ee9a7af
        Arrow.png 5df5b251fed0ac306cf859a30b59a4953d152483a4bed2b84e5bba1c667a1e64
        Correct.png 3a14b12635ebbcee3ea427fbdb4d20da73e4740ec7a51683d700a2d6b4b7861a
        Error.png 8d1032ef535a5c379bf78f9f565d3180ee3fc2d1cfef6892dee6e567728b619c
        NotSupported.png 1fbdeca7e5c105d677a39578e4bab82b89c8aa9f406ee681ede05635ea0f8c74
        UV.png ac37ff52fe06a4c8c35ad4e1e7e8da039dfa8afc9b629d40a44ca8b8cfe9d03d)

# Phase 8 extensions. KHR_mesh_quantization variants of models attributed above.
fetch_sample_variant(Avocado glTF-Quantized Avocado-Quantized
        Avocado.gltf 0cb153be897b36ca62e7c08f6f9921c764063d791e4cef249b95c928bc324b85
        Avocado.bin ec991f94879b1987d82e57e4edb13c0b48be65092177a541f146c2c71de27422
        Avocado_baseColor.png 385dce948c3b9e8bc93e1c930d796e72b02cbd474b121a160d577de95ebbb48f
        Avocado_normal.png 25783c211761b7e32497fdd3e2490f3bac05b738e5e2bc62fc5b78a270bb4e50
        Avocado_roughnessMetallic.png 33ee80f7ccfd36825acfbd5ef0a51326bea49e33efed852dca44798798bd6901)
fetch_sample_variant(AnimatedMorphCube glTF-Quantized AnimatedMorphCube-Quantized
        AnimatedMorphCube.gltf ff514453beb4b2130fe4c0857a71f8af568a86258f814b4c7b9ac9a55722a850
        AnimatedMorphCube.bin bde22d01f34dd8f5d83cfbb20a1a6d117ec48596157df5d484a58eba13cdff51)

# KHR_meshopt_compression: the variant with optional compression, fetched
# without its fallback .bin, which a decoder never reads, and beside it the
# variant that requires the extension, which shares MeshoptCubeTest.bin.
fetch_sample_files(MeshoptCubeTest "© 2025 Public (CC0), by Arseny Kapoulkine"
        e1bc648cc7d7c387332d82e73431b7e0c79ac40fbae051d2bedeefcaee769c0d
        glTF
        MeshoptCubeTest.gltf 8721150e3409425acf83aa21986e55880360ab084c17e96409c25fac53477f72
        MeshoptCubeTest.bin 6578c1d82c5cc2b228e9513e37f348ca89cdb24b5985aa0567efef8d3c014360
        row0.png a26715d56e91e83b19e336174494bd3e39cfc3a5f1b6f1166951a9ec38bf6baa
        row1.png 8b005615419b1efb98d3cce2fd9529fc53bd34337a317aece8cd4a7558053ec4
        row2.png b4e1d53d2a5492adc2d148b19b421733fb23edf1a0aded6fea1ec11c710f11b0
        row3.png ae96accde34a0a35ffe63a2fa4f777eaeacf6d3157e6ef69ba5da285949d7f77
        row4.png 689cf0ae16c22125a4a1ad44e0431aed1a92a101def096161d133ec56906bca3
        col0.png 250410286de74c532ee877b51b039228742a2e4d7fd611dce29230e841ab75f7
        col1.png 10a6db3432385dceaacb15a66f94ce79c6c2460d9b1ef1f25c3399bd2d0ee521
        col2.png 28f15b21a88b213315e13cdcb7914007934e69f3ed8b8dc9495f469d865d57e7
        col3.png d518c528b85d9c2c5915c5822b152ac8c162da1bc11a9581e5486d53ebaeb11a
        col4.png 8f5659a0451392c567217b432a6c83f65a6c22eb3a225e853daa45ec847abdb3)
download_sample(MeshoptCubeTest/glTF-Meshopt/MeshoptCubeTest.gltf
        MeshoptCubeTest/MeshoptCubeTest-Meshopt.gltf
        b5947609f3d8aba58de3d43101df3b635ffaaab5849431f8518af6a98a040433)

fetch_sample(SimpleInstancing "© 2023 Public (CC0), by Marco Hutter"
        1c9425627481346a8c226118f7000db7cd7f80198e9f54331f8b664d16726f3f
        bcf3b5efc3cffc3471dc2aafbd6ce3c2d91375976ef8c785d9b36e910615bb02)

# Phase 8 KHR_materials_* test models. The Compare* models are left out: they
# carry the Khronos logo, which is not CC0 or CC-BY.
fetch_sample(EmissiveStrengthTest "© 2022 AGI, by Ed Mackey (CC-BY 4.0)"
        074898ec4c3636230faffe0cacac7403c3f6135db61f943da28ffaa88ca2a39f
        9c35d0375eb3052e456ecbd63f3725f2cfd194602ba2387e28213e74a83dedf6)
fetch_sample(UnlitTest "© 2019 Analytical Graphics, Inc., by Ed Mackey (CC-BY 4.0)"
        e07b68c6fd9fbf73d372c610a681b89d6b013bdd1a506e46a411df82210a2481
        3093b96a6ac307a5e95d6e4f1097d977d1c514067fcae5b96d1b44c459d7187f)
fetch_sample(ClearCoatTest "© 2020 Analytical Graphics, Inc., by Ed Mackey (CC-BY 4.0)"
        c3a1cbe318cd043b937130af4eb83ec2ea0b03613387b1b7d769dfab4ac15948
        2a21cbc5df494391458b194dee0d2a42009de72c3af135ab17546109727117ff)
fetch_sample(SpecularTest "© 2021 Analytical Graphics, Inc., by Ed Mackey (CC-BY 4.0)"
        cf789c68c3ab4b74877da3c5992c612c213f9c901ed4fafbf9be362f434e48d9
        ba4efcf580044ed611a725df80d19eaf99535157daf430baa34fd1daa947d8a7)
fetch_sample(TransmissionTest "© 2020 Public (CC0), by Adobe"
        dd9732dae5517f8605ad4324d78b077b969c3e8357c056280d0a4e4b67797d15
        d2b3951c4809d7ebc2cdac547379402d5051d41fc7cf3719bdc489a518270975)
fetch_sample(TransmissionRoughnessTest "© 2021 Analytical Graphics, Inc., by Ed Mackey (CC-BY 4.0)"
        43ace8f8dfe0b6148dc4668e6a768c8853ba37cf1f0fe7de76eaf0ea8e94bb73
        c123f42eb1ceabe4e771e0903f9a45287b3b0e0e602d27a5c0c9ebf47eb10e23)
fetch_sample(AttenuationTest "© 2021 Analytical Graphics, Inc., by Ed Mackey (CC-BY 4.0)"
        7ca161b7f8a9e4b2ac1f7f75816b5848bb31f3b4c226c4cb731b487c8809b756
        4eb1a24a04fc9453b4d7d750a919325ed6fe68c704161d58fb75a222912881f6)
fetch_sample(IORTestGrid "© 2023 Public (CC0), by Eric Chadwick"
        863cf24d0e48892ec830a7c712e4eb8bf5c0fd6cc2ae2f34d213b216f0bd6c12
        8ae5db0d4a8b0ad0348bd8e45653246e141c1f6692027beea050d92ad362fe9b)

target_compile_definitions(EACPModelsTests PRIVATE
        EACP_MODELS_SAMPLE_DIRECTORY="${test_sample_directory}")
