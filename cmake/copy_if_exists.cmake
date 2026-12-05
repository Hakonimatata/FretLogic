# cmake -DSRC=<file> -DDST=<dir> -P copy_if_exists.cmake
# Copies an optional runtime file (the guitar model, created by tools/fetch_guitar_model.sh).
if(EXISTS "${SRC}")
    file(COPY "${SRC}" DESTINATION "${DST}")
endif()
